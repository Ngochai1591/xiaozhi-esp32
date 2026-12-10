// Guition JC4880P443 (ESP32-P4 + ESP32-C6, 4.3" ST7701S 480x800 MIPI-DSI, GT911, ES8311)
#include "wifi_board.h"
#include "codecs/es8311_audio_codec.h"
#include "application.h"
#include "display/lcd_display.h"
#include "robot_face_display.h"
#include "lvgl_theme.h"
#include "presence_detector.h"
#include "face_detect_wrapper.h"
#include "robot_profile.h"
#include "wallpaper.h"
#include "weather.h"
#include "quick_state.h"
#include "log_capture.h"
#include "update_checker.h"
#include "kiosk.h"
#include "ui_skin.h"
#include "mcp_server.h"
#include "settings.h"
#include "button.h"
#include "backlight.h"
#include "esp_video.h"
#include "esp_video_init.h"

#include <esp_log.h>
#include <cJSON.h>
#include <esp_check.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_mipi_dsi.h>
#include <esp_ldo_regulator.h>
#include <esp_lvgl_port.h>
#include "esp_lcd_touch_gt911.h"

#include "config.h"
#include "lcd_init_cmds.h"
#include "ov02c10.h"

#define TAG "JC4880P443"

class GuitionJc4880p443 : public WifiBoard {
private:
    i2c_master_bus_handle_t i2c_bus_ = nullptr;
    Button boot_button_;
    RobotFaceDisplay* display_ = nullptr;
    EspVideo* camera_ = nullptr;
    PresenceDetector* presence_ = nullptr;

    void InitializeI2c() {
        i2c_master_bus_config_t i2c_bus_cfg = {
            .i2c_port = I2C_NUM_1,
            .sda_io_num = AUDIO_CODEC_I2C_SDA_PIN,
            .scl_io_num = AUDIO_CODEC_I2C_SCL_PIN,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .intr_priority = 0,
            .trans_queue_depth = 0,
            .flags = {
                .enable_internal_pullup = 1,
            },
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_cfg, &i2c_bus_));
    }

    static void EnableDsiPhyPower() {
        static esp_ldo_channel_handle_t phy_pwr_chan = nullptr;
        esp_ldo_channel_config_t ldo_cfg = {
            .chan_id = MIPI_DSI_PHY_PWR_LDO_CHAN,
            .voltage_mv = MIPI_DSI_PHY_PWR_LDO_VOLTAGE_MV,
        };
        ESP_ERROR_CHECK(esp_ldo_acquire_channel(&ldo_cfg, &phy_pwr_chan));
        ESP_LOGI(TAG, "MIPI DSI PHY powered on");
    }

    static void PulseLcdReset() {
        gpio_config_t rst = {};
        rst.pin_bit_mask = 1ULL << PIN_NUM_LCD_RST;
        rst.mode = GPIO_MODE_OUTPUT;
        gpio_config(&rst);
        gpio_set_level(PIN_NUM_LCD_RST, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        gpio_set_level(PIN_NUM_LCD_RST, 1);
        vTaskDelay(pdMS_TO_TICKS(120));
    }

    // Manual ST7701S bring-up. The registry esp_lcd_st7701 driver leaves this panel black.
    void InitializeLcd() {
        EnableDsiPhyPower();

        esp_lcd_dsi_bus_handle_t dsi_bus = nullptr;
        esp_lcd_dsi_bus_config_t bus_config = {
            .bus_id = 0,
            .num_data_lanes = LCD_MIPI_DSI_LANE_NUM,
            .lane_bit_rate_mbps = LCD_MIPI_DSI_LANE_BITRATE_MBPS,
        };
        ESP_ERROR_CHECK(esp_lcd_new_dsi_bus(&bus_config, &dsi_bus));

        esp_lcd_panel_io_handle_t io = nullptr;
        esp_lcd_dbi_io_config_t dbi_config = {
            .virtual_channel = 0,
            .lcd_cmd_bits = 8,
            .lcd_param_bits = 8,
        };
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_dbi(dsi_bus, &dbi_config, &io));

        esp_lcd_dpi_panel_config_t dpi_config = {
            .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
            .dpi_clock_freq_mhz = LCD_DPI_CLOCK_MHZ,
            .in_color_format = LCD_COLOR_FMT_RGB565,
            .out_color_format = LCD_COLOR_FMT_RGB565,
            .num_fbs = 1,
            .video_timing = {
                .h_size = DISPLAY_WIDTH,
                .v_size = DISPLAY_HEIGHT,
                .hsync_pulse_width = 12,
                .hsync_back_porch = 42,
                .hsync_front_porch = 42,
                .vsync_pulse_width = 2,
                .vsync_back_porch = 8,
                .vsync_front_porch = 166,
            },
        };
        esp_lcd_panel_handle_t panel = nullptr;
        ESP_ERROR_CHECK(esp_lcd_new_panel_dpi(dsi_bus, &dpi_config, &panel));

        PulseLcdReset();
        for (size_t i = 0; i < sizeof(jc4880p443_lcd_init_cmds) / sizeof(jc4880p443_lcd_init_cmds[0]); i++) {
            const auto& c = jc4880p443_lcd_init_cmds[i];
            esp_err_t err = esp_lcd_panel_io_tx_param(io, c.cmd, c.len ? c.data : nullptr, c.len);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "LCD init cmd 0x%02X failed: %s", c.cmd, esp_err_to_name(err));
            }
            if (c.delay_ms) {
                vTaskDelay(pdMS_TO_TICKS(c.delay_ms));
            }
        }
        ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
        ESP_LOGI(TAG, "ST7701S panel up");

        display_ = new RobotFaceDisplay(io, panel, DISPLAY_WIDTH, DISPLAY_HEIGHT,
                                      DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y,
                                      DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
    }

    void InitializeTouch() {
        // Pulse GT911 reset (INT left as is), then probe both possible addresses.
        gpio_config_t rst = {};
        rst.pin_bit_mask = 1ULL << TOUCH_RST_GPIO;
        rst.mode = GPIO_MODE_OUTPUT;
        gpio_config(&rst);
        gpio_set_level(TOUCH_RST_GPIO, 0);
        vTaskDelay(pdMS_TO_TICKS(10));
        gpio_set_level(TOUCH_RST_GPIO, 1);
        vTaskDelay(pdMS_TO_TICKS(60));

        esp_lcd_panel_io_i2c_config_t tp_io_config = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
        if (i2c_master_probe(i2c_bus_, ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS, 100) == ESP_OK) {
            tp_io_config.dev_addr = ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS;
        } else if (i2c_master_probe(i2c_bus_, ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP, 100) == ESP_OK) {
            tp_io_config.dev_addr = ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP;
        } else {
            ESP_LOGE(TAG, "GT911 touch not found on I2C, touch disabled");
            return;
        }
        ESP_LOGI(TAG, "GT911 at 0x%02X", tp_io_config.dev_addr);
        tp_io_config.scl_speed_hz = 400 * 1000;

        esp_lcd_panel_io_handle_t tp_io = nullptr;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(i2c_bus_, &tp_io_config, &tp_io));

        esp_lcd_touch_config_t tp_cfg = {};
        tp_cfg.x_max = DISPLAY_WIDTH;
        tp_cfg.y_max = DISPLAY_HEIGHT;
        tp_cfg.rst_gpio_num = GPIO_NUM_NC;
        tp_cfg.int_gpio_num = GPIO_NUM_NC;
        esp_lcd_touch_handle_t tp = nullptr;
        if (esp_lcd_touch_new_i2c_gt911(tp_io, &tp_cfg, &tp) != ESP_OK) {
            ESP_LOGE(TAG, "GT911 init failed, touch disabled");
            return;
        }
        const lvgl_port_touch_cfg_t touch_cfg = {
            .disp = lv_display_get_default(),
            .handle = tp,
        };
        lvgl_port_add_touch(&touch_cfg);
    }

    // OV02C10 on the MIPI-CSI connector. SCCB shares the codec/touch I2C bus; the module has its own
    // clock, and reset/pwdn are pulled up on the board, so no pins are driven here.
    void InitializeCamera() {
        // Pull the board-local OV02C10 driver into the link: its auto-detect entry lives in a linker
        // section that nothing else references.
        volatile auto keep_detect = &ov02c10_detect;
        (void)keep_detect;

        esp_video_init_csi_config_t csi_config = {
            .sccb_config = {
                .init_sccb = false,
                .i2c_handle = i2c_bus_,
                .freq = CAMERA_SCCB_FREQ_HZ,
            },
            .reset_pin = GPIO_NUM_NC,
            .pwdn_pin = GPIO_NUM_NC,
        };
        esp_video_init_config_t video_config = {
            .csi = &csi_config,
        };
        camera_ = new EspVideo(video_config);
    }

    void InitializeButtons() {
        // BOOT works like a phone's power button: press to turn the screen off / on
        // (the robot stops listening while it is off), hold for the power menu.
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            if (display_ != nullptr) display_->ToggleLock();
        });
        boot_button_.OnLongPress([this]() {
            if (display_ != nullptr) display_->RequestPowerMenu();
        });
    }

public:

    // The server sets the robot's display name from the admin's agent name.
    // `wake_word` is accepted for compatibility with the server and ignored:
    // this build uses the stock WakeNet wake word.
    void InitializeTools() {
        auto& mcp_server = McpServer::GetInstance();
        mcp_server.AddTool("self.robot.set_identity",
            "Set the robot's display name. Called by the server; "
            "do not call it during a conversation.",
            PropertyList({
                Property("name", kPropertyTypeString),
                Property("wake_word", kPropertyTypeString, std::string("")),
            }),
            [this](const PropertyList& properties) -> ReturnValue {
                std::string name = properties["name"].value<std::string>();
                if (name.empty() || name.size() > 64) {
                    return "{\"success\": false, \"message\": \"name must be 1-64 bytes\"}";
                }
                {
                    Settings robot("robot", true);
                    robot.SetString("name", name);
                }
                if (display_ != nullptr) {
                    display_->SetRobotName(name);
                }
                return "{\"success\": true, \"restart\": false}";
            });

        // Per-agent device profile (robot_profile.h). Called by the server after connecting;
        // hidden from the LLM on the server side, like set_identity.
        mcp_server.AddTool("self.robot.set_profile",
            "Set the robot's device profile (JSON). Called by the server; do not call it during a conversation.",
            PropertyList({Property("profile", kPropertyTypeString)}),
            [](const PropertyList& properties) -> ReturnValue {
                std::string err;
                if (!RobotProfileStore::Instance().SetFromJson(properties["profile"].value<std::string>(), &err)) {
                    return std::string("{\"success\": false, \"message\": \"") + err + "\"}";
                }
                return "{\"success\": true}";
            });

        // Show a QR code on the screen (a booking link, the clinic's Zalo, directions...).
        mcp_server.AddTool("self.screen.show_qr",
            "Show a QR code on the robot's screen for the visitor to scan with their phone, for example a "
            "booking link, a map link or a Zalo/website address. `text` is what the QR code contains (a URL or "
            "short text, max 300 characters); `caption` is a short line shown under it; `seconds` is how long "
            "it stays on screen.",
            PropertyList({
                Property("text", kPropertyTypeString),
                Property("caption", kPropertyTypeString, std::string("")),
                Property("seconds", kPropertyTypeInteger, 60, 5, 600),
            }),
            [this](const PropertyList& properties) -> ReturnValue {
                std::string text = properties["text"].value<std::string>();
                if (text.empty() || text.size() > 300) {
                    return "{\"success\": false, \"message\": \"text must be 1-300 bytes\"}";
                }
                if (display_ != nullptr) {
                    display_->ShowQr(text, properties["caption"].value<std::string>(), properties["seconds"].value<int>());
                }
                return "{\"success\": true}";
            });
        mcp_server.AddTool("self.screen.hide_qr", "Hide the QR code shown on the screen.", PropertyList(),
            [this](const PropertyList&) -> ReturnValue {
                if (display_ != nullptr) display_->HideQr();
                return "{\"success\": true}";
            });

        // Home screen data from the server (user-only: hidden from the LLM).
        mcp_server.AddUserOnlyTool("self.home.set_widgets",
            "Set the info cards on the home screen: a JSON array (max 3) of {icon, title, text}; "
            "icon is one of weather, calendar, mail, alarm, star, notify, robot, info.",
            PropertyList({Property("widgets", kPropertyTypeString)}),
            [this](const PropertyList& properties) -> ToolResult {
                std::string err;
                if (display_ == nullptr || !display_->SetHomeWidgets(properties["widgets"].value<std::string>(), &err)) {
                    return std::unexpected(err.empty() ? std::string("no display") : err);
                }
                return true;
            });
        mcp_server.AddUserOnlyTool("self.home.set_wallpaper",
            "Set one home screen wallpaper / photo frame picture from a JPEG URL (max 3 MB). "
            "An empty url removes it.",
            PropertyList({Property("url", kPropertyTypeString)}),
            [](const PropertyList& properties) -> ToolResult {
                std::string url = properties["url"].value<std::string>();
                std::vector<std::string> urls;
                if (!url.empty()) urls.push_back(url);
                PhotoRotator::Instance().SetPhotos(urls, 300);
                return true;
            });
        mcp_server.AddUserOnlyTool("self.home.set_photos",
            "Set the home screen photos as a slideshow: `urls` is a JSON array of JPEG URLs (max 20, "
            "each max 3 MB); the picture changes every `interval` seconds (30..86400). An empty array "
            "removes the wallpaper.",
            PropertyList({
                Property("urls", kPropertyTypeString),
                Property("interval", kPropertyTypeInteger, 300, 30, 86400),
            }),
            [](const PropertyList& properties) -> ToolResult {
                std::vector<std::string> urls;
                cJSON* arr = cJSON_Parse(properties["urls"].value<std::string>().c_str());
                if (!cJSON_IsArray(arr)) {
                    if (arr) cJSON_Delete(arr);
                    return std::unexpected(std::string("urls must be a JSON array of strings"));
                }
                cJSON* it = nullptr;
                cJSON_ArrayForEach(it, arr) {
                    if (urls.size() >= 20) break;
                    if (cJSON_IsString(it) && it->valuestring[0]) urls.push_back(it->valuestring);
                }
                cJSON_Delete(arr);
                PhotoRotator::Instance().SetPhotos(urls, properties["interval"].value<int>());
                return true;
            });

        // ---- Stand-alone home screen apps (info_apps.h). User-only: the admin sets them.
        mcp_server.AddUserOnlyTool("self.home.set_location",
            "Set the location of the weather app: name shown on screen, latitude and longitude "
            "as decimal strings (e.g. \"10.8231\", \"106.6297\").",
            PropertyList({
                Property("name", kPropertyTypeString),
                Property("lat", kPropertyTypeString),
                Property("lon", kPropertyTypeString),
            }),
            [](const PropertyList& properties) -> ToolResult {
                std::string name = properties["name"].value<std::string>();
                double lat = atof(properties["lat"].value<std::string>().c_str());
                double lon = atof(properties["lon"].value<std::string>().c_str());
                if (name.empty() || lat < -90 || lat > 90 || lon < -180 || lon > 180 || (lat == 0 && lon == 0)) {
                    return std::unexpected(std::string("need a name and a valid lat/lon"));
                }
                WeatherService::Instance().SetLocation(name.substr(0, 40), lat, lon);
                return true;
            });
        auto list_tool = [this, &mcp_server](const char* name, const char* help, const char* prop, int which) {
            mcp_server.AddUserOnlyTool(name, help,
                PropertyList({Property(prop, kPropertyTypeString)}),
                [this, prop, which](const PropertyList& properties) -> ToolResult {
                    if (display_ == nullptr) return std::unexpected(std::string("no display"));
                    std::string json = properties[prop].value<std::string>();
                    std::string err;
                    auto& apps = display_->apps();
                    bool ok = which == 0 ? apps.SetEvents(json, &err)
                            : which == 1 ? apps.SetNotes(json, &err) : apps.SetNews(json, &err);
                    if (!ok) return std::unexpected(err);
                    return true;
                });
        };
        list_tool("self.home.set_events",
            "Calendar app: today's appointments/events as a JSON array (max 12) of "
            "{time, title, date}; date is YYYY-MM-DD (empty = shown every day).", "events", 0);
        list_tool("self.home.set_notes",
            "Notes app: a JSON array (max 12) of {text, meta}; meta is a short line such as a date.",
            "notes", 1);
        list_tool("self.home.set_news",
            "News app: headlines as a JSON array (max 12) of {title, source, time}.", "news", 2);

        mcp_server.AddUserOnlyTool("self.home.notify",
            "Show a notification in the pull-down panel (a short sound unless Do Not Disturb is on).",
            PropertyList({
                Property("title", kPropertyTypeString),
                Property("text", kPropertyTypeString),
            }),
            [this](const PropertyList& properties) -> ToolResult {
                if (display_ == nullptr) return std::unexpected(std::string("no display"));
                std::string title = properties["title"].value<std::string>();
                if (title.empty()) return std::unexpected(std::string("title is empty"));
                display_->Notify("message", title, properties["text"].value<std::string>());
                return true;
            });

        // Staff/debug: the last lines of the device log, for the admin (no cable needed).
        // User-only: the LLM (visitors) cannot read it.
        mcp_server.AddUserOnlyTool("self.debug.get_logs",
            "Return the last lines of the device log (newest last).",
            PropertyList({Property("lines", kPropertyTypeInteger, 120, 10, 200)}),
            [](const PropertyList& properties) -> ReturnValue {
                if (!log_capture::Enabled()) {
                    log_capture::SetEnabled(true);   // from now on (stays on until the next reboot)
                    return std::string("(log capture started now: read again in a few seconds)");
                }
                return log_capture::Snapshot(properties["lines"].value<int>());
            });

        // Staff/debug: live ESP log on the screen instead of the face.
        // User-only, so the admin can toggle it but the LLM (visitors) cannot.
        mcp_server.AddUserOnlyTool("self.screen.show_logs",
            "Show the live device log on the screen instead of the robot face.",
            PropertyList({Property("enabled", kPropertyTypeBoolean)}),
            [this](const PropertyList& properties) -> ReturnValue {
                bool on = properties["enabled"].value<bool>();
                if (display_ != nullptr) {
                    display_->SetShowLogs(on);
                }
                return std::string("{\"success\": true, \"show_logs\": ") + (on ? "true" : "false") + "}";
            });

        if (display_ != nullptr) {
            // "Đổi Wi-Fi" in the settings panel (hold the top bar 3 s).
            display_->SetThemeSwitchHandler([this](bool dark) {
                Application::GetInstance().Schedule([this, dark]() {
                    auto theme = LvglThemeManager::GetInstance().GetTheme(dark ? "dark" : "light");
                    if (theme != nullptr && display_ != nullptr) display_->SetTheme(theme);
                });
            });
            display_->SetWifiResetHandler([this]() {
                Application::GetInstance().Schedule([this]() { EnterWifiConfigMode(); });
            });
        }
    }

    GuitionJc4880p443() : boot_button_(BOOT_BUTTON_GPIO) {
        log_capture::Install();   // hook only; capture starts with the on-screen log or the admin
        RobotProfileStore::Instance().Load();
        QuickState::Get().Load();
        InitializeI2c();
        InitializeLcd();
        InitializeTouch();
        InitializeCamera();
        InitializeButtons();
        InitializeTools();
        PhotoRotator::Instance().Start(display_);
        WeatherService::Instance().Start([this](const WeatherData& data) {
            if (display_ != nullptr) display_->apps().SetWeather(data);
        });
        if (camera_ != nullptr && display_ != nullptr) {
            // Here, on the main task: the presence task's stack is in PSRAM and must not
            // touch the flash (probing the model partition, loading the model).
            FaceFeatPrepare();
            presence_ = new PresenceDetector(camera_, display_);
            presence_->Start();
        }
        // Pull to refresh in the apps: the robot fetches the weather itself; the calendar,
        // notes and news come from the server (it answers with self.home.set_*).
        if (display_ != nullptr) {
            display_->apps().SetRefreshHandler([](int id) {
                if (id == InfoApps::kWeather) {
                    WeatherService::Instance().RefreshNow();
                    return;
                }
                const char* app = id == InfoApps::kCalendar ? "calendar" : id == InfoApps::kNotes ? "notes" : "news";
                char buf[120];
                snprintf(buf, sizeof(buf),
                         R"({"jsonrpc":"2.0","method":"notifications/refresh","params":{"app":"%s"}})", app);
                Application::GetInstance().SendMcpMessage(buf);
            });
        }
        // New firmware every 30 min while nobody uses the robot (5 min without a touch,
        // the assistant closed or the screen off), or now from the power menu.
        UpdateChecker::Instance().Start(
            [this]() {
                if (display_ == nullptr) return false;
                if (Application::GetInstance().GetDeviceState() != kDeviceStateIdle) return false;
                return display_->IsLocked() || (!display_->AssistantOpen() && display_->InactiveMs() > 5 * 60 * 1000);
            },
            [this](const std::string& title, const std::string& text) {
                if (display_ != nullptr) display_->Notify("info", title, text, false);
            });
        GetBacklight()->RestoreBrightness();
    }

    // Sent with every OTA check (at boot and every 30 min): lets the admin see how the
    // robot is doing without a cable.
    virtual std::string GetBoardJson() override {
        std::string json = WifiBoard::GetBoardJson();
        if (json.empty() || json.back() != '}') return json;
        json.pop_back();
        char buf[320];
        snprintf(buf, sizeof(buf),
                 R"(,"reset_reason":"%s","uptime_s":%lld,"free_internal":%u,"min_free_internal":%u,)"
                 R"("free_psram":%u,"ui_style":"%s","kiosk":%s,"screen_off":%s})",
                 ResetReason(), (long long)(esp_timer_get_time() / 1000000),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                 EffectiveStyle() == UiStyle::kIos ? "ios" : "metro",
                 kiosk::Enabled() ? "true" : "false",
                 display_ != nullptr && display_->IsLocked() ? "true" : "false");
        return json + buf;
    }

    static const char* ResetReason() {
        switch (esp_reset_reason()) {
            case ESP_RST_POWERON: return "power_on";
            case ESP_RST_SW: return "restart";
            case ESP_RST_PANIC: return "crash";
            case ESP_RST_INT_WDT:
            case ESP_RST_TASK_WDT:
            case ESP_RST_WDT: return "watchdog";
            case ESP_RST_BROWNOUT: return "brownout";
            case ESP_RST_DEEPSLEEP: return "deep_sleep";
            case ESP_RST_EXT: return "reset_pin";
            default: return "other";
        }
    }

    virtual AudioCodec* GetAudioCodec() override {
        static Es8311AudioCodec audio_codec(i2c_bus_, I2C_NUM_1,
            AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_MCLK, AUDIO_I2S_GPIO_BCLK, AUDIO_I2S_GPIO_WS,
            AUDIO_I2S_GPIO_DOUT, AUDIO_I2S_GPIO_DIN,
            AUDIO_CODEC_PA_PIN, AUDIO_CODEC_ES8311_ADDR);
        static bool gain_set = false;
        if (!gain_set) {
            // Default ES8311 mic gain (30 dB) is too quiet for the wake word on this board.
            // "Độ nhạy mic" in the settings (default AUDIO_INPUT_GAIN_DB)
            audio_codec.SetInputGain(QuickState::Get().mic_gain_x10.load() / 10.0f);
            gain_set = true;
        }
        return &audio_codec;
    }

    // The assistant is its own app: no wake word on the home screen, in other apps or
    // while the screen is off.
    virtual bool AcceptsWakeWord() override {
        auto& q = QuickState::Get();
        if (q.mic_off.load()) return false;
        if (display_ != nullptr && !display_->AssistantOpen()) return false;
        // "Chỉ nghe khi có người nhìn" (crowded places): someone near looked at the robot
        // in the last 5 s. Only while the camera watches; otherwise as before.
        if (q.look_to_talk.load() && presence_ != nullptr && presence_->Watching() &&
            !presence_->LookedWithin(5000)) {
            return false;
        }
        return true;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }

    virtual Camera* GetCamera() override {
        return camera_;
    }

    virtual Backlight* GetBacklight() override {
        static PwmBacklight backlight(DISPLAY_BACKLIGHT_PIN, DISPLAY_BACKLIGHT_OUTPUT_INVERT, 5000);
        return &backlight;
    }
};

DECLARE_BOARD(GuitionJc4880p443);
