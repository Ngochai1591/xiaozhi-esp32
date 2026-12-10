#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

// Guition JC4880P443 (JC4880P443C_I_W), ESP32-P4 + ESP32-C6, 4.3" ST7701S 480x800 MIPI-DSI
// Pin map: https://github.com/ultramcu/guition-jc4880p443c-i-w

#include <driver/gpio.h>

#define AUDIO_INPUT_SAMPLE_RATE  24000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000

#define AUDIO_I2S_GPIO_MCLK GPIO_NUM_13
#define AUDIO_I2S_GPIO_BCLK GPIO_NUM_12
#define AUDIO_I2S_GPIO_WS   GPIO_NUM_10
#define AUDIO_I2S_GPIO_DOUT GPIO_NUM_9
#define AUDIO_I2S_GPIO_DIN  GPIO_NUM_48

#define AUDIO_CODEC_PA_PIN      GPIO_NUM_11   // NS4150 enable
#define AUDIO_CODEC_I2C_SDA_PIN GPIO_NUM_7    // shared with GT911
#define AUDIO_CODEC_I2C_SCL_PIN GPIO_NUM_8
#define AUDIO_CODEC_ES8311_ADDR ES8311_CODEC_DEFAULT_ADDR
#define AUDIO_INPUT_GAIN_DB     (37.5f)  // ES8311 mic PGA, default in codec is 30 dB

#define BOOT_BUTTON_GPIO GPIO_NUM_35

#define TOUCH_RST_GPIO   GPIO_NUM_3

// OV02C10 camera (MIPI-CSI), SCCB at 0x36 on the shared I2C bus
#define CAMERA_SCCB_FREQ_HZ (100000)

#define DISPLAY_WIDTH  (480)
#define DISPLAY_HEIGHT (800)
#define PIN_NUM_LCD_RST                 GPIO_NUM_5
#define DISPLAY_BACKLIGHT_PIN           GPIO_NUM_23
#define DISPLAY_BACKLIGHT_OUTPUT_INVERT false
#define LCD_MIPI_DSI_LANE_NUM           (2)
#define LCD_MIPI_DSI_LANE_BITRATE_MBPS  (500)
#define LCD_DPI_CLOCK_MHZ               (34)

#define MIPI_DSI_PHY_PWR_LDO_CHAN       (3)
#define MIPI_DSI_PHY_PWR_LDO_VOLTAGE_MV (2500)

#define DISPLAY_SWAP_XY  false
#define DISPLAY_MIRROR_X false
#define DISPLAY_MIRROR_Y false
#define DISPLAY_OFFSET_X 0
#define DISPLAY_OFFSET_Y 0

// Robot name until the server sends one (admin agent name)
#define ROBOT_DEFAULT_NAME "Cục Vàng"

// Presence greeting (presence_detector.cc)
#define PRESENCE_INTERVAL_MS 300        // how often a frame is checked
#define PRESENCE_MIN_SCORE 0.5f         // face detector confidence
#define PRESENCE_MIN_FACE_WIDTH 0.07f   // face width / frame width; ~1.2 m away
#define PRESENCE_DWELL_MS 1000          // must stay this long before the greeting
#define PRESENCE_LEAVE_MS 5000          // nobody in view this long = the visit is over
#define PRESENCE_LEAVE_TALKING_MS 8000  // ... while listening, and no voice for 4 s either (speaking: hard limit only)
#define PRESENCE_LEAVE_HARD_MS 15000    // ... in any case
#define PRESENCE_FEAT_EVERY_MS 1500     // visitor signature (same person?) this often
#define PRESENCE_SAME_PERSON 0.35f      // face-embedding similarity below this = another person
#define PRESENCE_SAME_LOOK 0.75f        // colour-signature similarity below this = another person
#define PRESENCE_SWITCH_FRAMES 3        // ... this many checks in a row (idle, or right after a gap)
#define PRESENCE_SWITCH_FRAMES_TALKING 10  // ... during a conversation without a gap in view
#define PRESENCE_GAP_MS 800             // no face this long, then a face again = maybe someone else
#define LISTEN_MAX_MS 15000             // one listening turn at most this long (noise, music)
#define PRESENCE_LOOK_LISTEN_MS 4000    // "Chỉ nghe khi có người nhìn": nobody looking this long while listening = end
#define PRESENCE_ABANDON_MS 8000        // listening, nobody in view and no voice: end the chat
#define PRESENCE_ABANDON_HARD_MS 20000  // listening, nobody in view (even with noise): end the chat
#define PRESENCE_MIRROR_X 0             // 1 if the eyes look the wrong way
#define PRESENCE_VISITOR_TEXT "[Có khách vừa tới trước quầy lễ tân]"

#endif // _BOARD_CONFIG_H_
