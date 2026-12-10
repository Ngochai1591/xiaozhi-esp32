# Guition JC4880P443 (4.3", ESP32-P4 + ESP32-C6)

- MCU: ESP32-P4 (JC-ESP32P4-M3 module), 16 MB flash, 32 MB PSRAM
- Wi-Fi/BT: ESP32-C6 co-processor over SDIO (ESP-Hosted)
- LCD: 4.3" ST7701S 480x800 MIPI-DSI (2 lanes), manual init (the registry st7701 driver leaves the panel black)
- Touch: GT911 on I2C (SDA 7 / SCL 8), reset GPIO3
- Audio: ES8311 codec (mic + DAC) + NS4150 amp, PA enable GPIO11
- Camera: OV02C10 (MIPI-CSI, SCCB 0x36), 1288x728 RAW10 1-lane. The sensor is not in esp_cam_sensor, so the
  driver ships in this folder (see OV02C10_NOTICE.md) and its ISP tuning is added by `main/project_include.cmake`.
  The tuning is a generic starting point; colours/exposure may need adjusting.

## Variants

Only the rev 3 (V3) variant is built. For an older rev < 3 board, add back a build with
`CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y` and `CONFIG_ESP32P4_REV_MIN_100=y`.

| Build name | Chip |
|---|---|
| `guition-jc4880p443-v3` | ESP32-P4 rev 3.x (SKU 10150002-V3) |

The chip revision is printed in the first lines of the boot log (`chip revision: v1.3` / `v3.x`).

## Server

The build defaults to the self-hosted server: `CONFIG_OTA_URL=https://robot.trolyai.io.vn/xiaozhi/ota/`
(set in `config.json`). It can still be changed in the Wi-Fi setup page under Advanced.

## Build

```bash
python scripts/build.py guition/jc4880p443 --name guition-jc4880p443-v3
```

## Known issue: ESP32-C6 firmware

Many boards ship the C6 with ESP-Hosted slave 2.3.0, while this project uses ESP-Hosted 2.12.x
on the host. If Wi-Fi never connects (association drops / SDIO errors), flash the C6 with a
matching ESP-Hosted slave image over UART on header JP1 (C6_U0RXD / C6_U0TXD / C6_IO9 / C6_CHIP_PU).
See https://github.com/ultramcu/guition-jc4880p443c-i-w for the procedure.

Pin map and panel init: https://github.com/ultramcu/guition-jc4880p443c-i-w and
https://github.com/ultramcu/guition-jc4880p4-bsp (MIT).

## Robot face

- `robot_face_display.{h,cc}` replaces the emoji with a drawn face (eyes,
  mouth, blinking) for a clinic receptionist. The look follows the device
  state (idle, listening, thinking, speaking) and the LLM emotion.
- Status lines are shown in Vietnamese by the display itself, whatever the
  build language (CI builds English; language and wake word are build
  parameters in this repo, not board options).
- The robot name (top bar, idle status, subtitle speaker line) defaults to
  `ROBOT_DEFAULT_NAME` in `config.h`. A server can change it at runtime with the
  device MCP tool `self.robot.set_identity` (`name`; `wake_word` is ignored).

## Presence greeting

- `presence_detector.{h,cc}` runs ESP-DL face *detection* (component
  `espressif/human_face_detect`, model in flash) on camera frames every
  `PRESENCE_INTERVAL_MS`. Frames are borrowed with `EspVideo::GrabFrame()` and
  never leave the board.
- When a face at least `PRESENCE_MIN_FACE_WIDTH` of the frame wide stays for
  `PRESENCE_DWELL_MS` while the device is idle, it calls
  `Application::WakeWordInvoke(PRESENCE_VISITOR_TEXT)`. The server's prompt
  decides what to do with that text (take one photo, recognise, greet).
- Visits: a visit starts with the first face and ends when nobody has been seen for
  `PRESENCE_LEAVE_MS` (5 s; during a conversation 6 s without face *and* voice, at most
  15 s), or when another person stands in front. Each visit is greeted once, only when
  the visitor looks at the robot (head direction from the 5 face landmarks).
- Same person? Every `PRESENCE_FEAT_EVERY_MS` the board computes a signature of the
  visitor and compares it with the visit's (RAM only, never stored or sent): a face
  embedding (ESP-DL `human_face_recognition`, MFN, about 80 ms) when the
  `human_face_feat` partition holds the model, otherwise a colour signature of the
  clothes (or of the head).
  `PRESENCE_SWITCH_FRAMES` mismatches in a row = another person.
- When a visit ends, a running conversation ends (answer aborted, listening stopped), and
  the server gets an MCP notification `notifications/visitor` with `event`
  `arrived` / `left` / `switched`, `visit`, `looking`, `faces`, so it can forget the
  previous visitor's conversation (the WebSocket stays open between chats).
- "Chỉ nghe khi có người nhìn" (Cài đặt): the wake word counts only when someone near
  looked at the robot in the last 5 s (while the camera watches).
- The eyes follow the face (`PRESENCE_MIRROR_X` flips the direction). Tunables are in
  `config.h`; the log line `Presence: detect ... ms, face ... yaw ...` every 5 s helps
  tune them.


## Font

`font_bvp_30.c` is Be Vietnam Pro Medium (SIL Open Font License
1.1, © Be Vietnam Pro project authors), converted with `lv_font_conv` (4 bpp, `--no-compress`: this build has
LV_USE_FONT_COMPRESSED off, compressed glyphs would draw nothing) for
ASCII, Latin-1, typographic quotes/dashes and the full Vietnamese range
(U+0102–U+01B0 subset, U+1EA0–U+1EF9, ₫). Not used for the labels yet: set as
a label font it drew nothing on the device (cause under investigation, see the
"Be Vietnam Pro: glyph" boot log line). The labels use the stock theme font.

## Partition table

`partitions/v2/16m_jc4880p443.csv`: two 6.5 MB app slots (OTA kept), a 1.4 MB
`human_face_feat` partition with the ESP-DL face-recognition model (MFN, ~1.3 MB, kept
once instead of in both app slots) and a 1.5 MB assets partition. The default assets
carry only the wake word model (no CJK "common" font, `DEFAULT_ASSETS_SKIP_TEXT_FONT`
in main/CMakeLists.txt), so an emoji pack made in the admin theme generator has about
1 MB of room; choose no extra font there.

A new partition table needs a full flash once (`merged-binary.bin` at `0x0`, which also
writes the model and wipes the NVS: Wi-Fi and settings). OTA cannot change it: an app
updated over the air on the old table runs without the model (colour signatures).

## Online assets flash

The admin's "Flash online" stores a download URL (`self.assets.set_download_url`) and
reboots the board; after Wi-Fi comes up the board downloads `assets.bin` into the assets
partition. If a download is interrupted the partition is left invalid; the next pending
URL still downloads and repairs it (see `Application::CheckAssetsVersion`).

## Settings panel and on-screen log

- Hold the top of the screen (top 160 px) for 3 seconds, or hold BOOT ~2 s, to open **Cài đặt**: volume,
  brightness (10–100), Wi-Fi name / signal / IP, **Hiện log**, and **Đổi Wi-Fi**
  (tap twice: the board drops the current network and starts Wi-Fi setup).
  The panel closes after 45 s without a touch.
- **Hiện log** replaces the face with the live ESP log (last ~48 lines, newest at
  the bottom). It is remembered across reboots (NVS `robot/show_logs`). The serial
  console still gets every line.
- The admin can toggle it with the user-only MCP tool
  `self.screen.show_logs {"enabled": true|false}`. Volume and brightness also use
  the stock tools `self.audio_speaker.set_volume` and `self.screen.set_brightness`.

## Device profile per agent (role)

The server sends a profile after connecting with the MCP tool `self.robot.set_profile`
`{"profile": "<json>"}`; the board keeps the last one in NVS (`robot/profile`). Every field is
optional; defaults are the clinic receptionist:

```json
{
  "greet": true,
  "camera_notice": true,
  "lip_sync": true,
  "idle_info": "Giờ khám: 7:00 - 17:00\nThứ 7: 7:00 - 12:00",
  "buttons": [
    {"label": "Giờ khám", "say": "Phòng khám mở cửa lúc mấy giờ?"},
    {"label": "Gọi nhân viên", "say": "[Khách bấm nút Gọi nhân viên]"}
  ],
  "sleep": {"from": "21:00", "to": "06:30"}
}
```

- `greet`: greet a visitor who stops in front of the camera.
- `camera_notice`: the camera notice line at the bottom.
- `lip_sync`: the mouth follows the loudness of the voice (otherwise a fixed animation).
- `idle_info`: a card shown while idle; `buttons` (max 4): tapping one sends `say` to the server
  as if the visitor had said it.
- `sleep`: screen off and no greeting between the two times while idle; a touch or the wake
  word wakes it.
- `orientation`: `"portrait"`, `"landscape"` (rotated 90°) or `"landscape_flip"` (270°). Absent:
  the "Màn hình ngang" switch in the settings panel decides. In landscape the face is on the left,
  the subtitle and the idle box on the right, and presence detection is off (the camera would
  see faces sideways).

Other tools: `self.screen.show_qr {text, caption, seconds}` (callable by the LLM) and
`self.screen.hide_qr`.

## Home screen (phone-like launcher)

Turned on by the profile (`"home": true`) or the "Màn hình chính" switch in the settings panel.
Big clock and date, up to 3 info cards from the server, and 8 apps: Trợ lý (the robot face),
Thời tiết / Lịch / Ghi chú / Tin tức (ask the assistant), Hẹn giờ (countdown, Pomodoro),
Khung ảnh (the wallpaper full screen with a small clock), Cài đặt. The wake word or a
conversation opens the assistant; 30 s idle without a touch brings the home screen back.

Server (user-only MCP tools, hidden from the LLM):
- `self.home.set_widgets {"widgets": "[{\"icon\":\"weather\",\"title\":\"29° · Mưa nhẹ\",\"text\":\"TP.HCM, 25-32°\"}]"}`
  (icon: weather, calendar, mail, alarm, star, notify, robot, info).
- `self.home.set_wallpaper {"url": "https://.../photo.jpg"}` (JPEG, max 3 MB; the URL is saved and
  the picture reloaded after a reboot; an empty url removes it).

### Slideshow ảnh (khung ảnh)

`self.home.set_photos` (user-only, server gọi): `{"urls": "[\"http://.../a.jpg\", \"http://.../b.jpg\"]", "interval": 300}`
- `urls`: mảng JSON tối đa 20 ảnh JPEG (mỗi ảnh ≤ 3 MB); mảng rỗng = bỏ hình nền.
- `interval`: số giây đổi ảnh (30..86400). Danh sách lưu NVS, tự chạy lại sau khi khởi động.
- `self.home.set_wallpaper {"url": ...}` vẫn dùng được (= 1 ảnh).

### Cử chỉ kiểu điện thoại

- **Thanh trạng thái** (trên cùng): giờ, trạng thái hội thoại (mic / loa) và sóng Wi-Fi.
  **Kéo xuống** (hoặc chạm) để mở bảng điều khiển nhanh: Giao diện tối, Màn hình chính,
  Xoay ngang, Hiện log, Wi-Fi, Cài đặt, thanh độ sáng và âm lượng. Kéo lên, chạm ra ngoài
  hoặc để yên 20 giây là đóng.
- **Thanh home** (dưới cùng, chỉ hiện khi đang mở app hoặc trợ lý và Màn hình chính đang bật):
  **vuốt lên** để về màn hình chính. Nếu robot đang nói/nghe thì cuộc trò chuyện được kết thúc.
- Giữ BOOT hoặc giữ phần trên màn hình 3 giây vẫn mở Cài đặt như cũ.

### Chạy như điện thoại

- Khởi động vào **màn hình chính** (mặc định bật; tắt được trong Cài đặt / bảng kéo xuống).
- **Trợ lý là một app riêng**: chỉ khi app Trợ lý đang mở thì robot mới nghe wake word và
  chào khách trước camera. Ở màn hình chính hoặc app khác, wake word bị bỏ qua. Trợ lý mở
  cho tới khi vuốt lên (không tự quay về).
- **BOOT = nút nguồn**: bấm để tắt/mở màn hình (tắt thì robot ngừng nghe, chạm không có tác
  dụng); giữ ~2 giây để mở menu nguồn (Tắt màn hình / Khởi động lại / Cài đặt / Huỷ).
  Lúc đang khởi động, bấm BOOT vẫn vào chế độ cài Wi-Fi như cũ.
- App riêng (không qua trợ lý):
  - **Thời tiết**: robot tự lấy từ Open-Meteo mỗi 30 phút. Vị trí:
    `self.home.set_location {"name":"TP.HCM","lat":"10.8231","lon":"106.6297"}` (mặc định TP.HCM).
  - **Lịch**: lịch tháng trên robot + lịch hẹn hôm nay:
    `self.home.set_events {"events":"[{\"time\":\"08:00\",\"title\":\"Khám tổng quát\",\"date\":\"2026-12-07\"}]"}`
  - **Ghi chú**: `self.home.set_notes {"notes":"[{\"text\":\"...\",\"meta\":\"Hôm nay\"}]"}`
  - **Tin tức**: `self.home.set_news {"news":"[{\"title\":\"...\",\"source\":\"VnExpress\",\"time\":\"1 giờ trước\"}]"}`
  - Tối đa 12 mục mỗi danh sách; lưu NVS. Tất cả là tool user-only (LLM không gọi được).
  - Màn hình chính tự hiện thẻ thời tiết khi server chưa gửi thẻ nào (`self.home.set_widgets`).

### Bảng kéo xuống (cài đặt nhanh + thông báo)

12 ô: Wi-Fi, **Tắt mic** (không nghe gì, kể cả trong Trợ lý), **Im lặng** (loa về 0, bật lại
trả âm lượng cũ), **Không làm phiền** (không chào khách, thông báo không kêu), **Camera**
(tắt = không nhận diện khuôn mặt), Giao diện tối, Xoay ngang, Màn hình chính, **Tự tắt màn**
(Tắt / 1 / 5 / 15 phút; không tự tắt khi đang mở Trợ lý hoặc Khung ảnh), Hẹn giờ, Hiện log,
Cài đặt. (Ô "Hẹn giờ" đã đổi thành **Chạm để nói**, app Hẹn giờ vẫn ở màn hình chính.) Các trạng thái lưu NVS. Thanh trạng thái hiện icon: camera đang theo dõi, mic tắt,
im lặng, không làm phiền, có thông báo chưa đọc.

Thông báo: hết giờ hẹn (robot tự sáng màn), mất Wi-Fi, hoặc server gửi
`self.home.notify {"title":"Từ quầy","text":"Mời BS. Lan lên tầng 2"}` (user-only).

### Chỗ đông người

- **Chạm để nói** (ô trong bảng kéo xuống): trong app Trợ lý, chạm vào màn hình để bắt đầu
  nói, chạm lần nữa để gửi (chế độ dừng thủ công). Robot không phải tự đoán lúc nào bạn nói
  xong, nên tiếng ồn xung quanh không làm nó nghe mãi.
- **Độ nhạy mic** (Cài đặt, 18–42 dB, mặc định 37,5): giảm xuống ~30 dB ở chỗ ồn để mic chỉ
  thu người đứng gần. Áp dụng ngay, lưu NVS.
- Phía server: tăng ngưỡng VAD và giới hạn độ dài một câu (xem docs của clinic-receptionist).

### Font

Chỉ còn **Be Vietnam Pro** (OFL, đủ tiếng Việt, không nén): 30 px làm font chính
(`BUILTIN_TEXT_FONT font_bvp_30_4`, file `font_bvp_30_4.c`) và 16 px cho màn hình log.
Noto basic và Montserrat (thiếu dấu tiếng Việt) đã bỏ; font mặc định của LVGL là UNSCII 8
(chỉ dùng khi một widget không có font nào). Icon vẫn là Material Symbols.

### Hai kiểu giao diện: Windows Phone / iPhone

Chọn ở ô **Giao diện** trong bảng kéo xuống (mở danh sách chọn: Windows Phone / iPhone), ô chọn (dropdown) **Giao diện** trong Cài đặt, hoặc từ admin theo agent: profile `"ui_style": "metro" | "ios"`
(ưu tiên hơn lựa chọn trên máy). **Màu nhấn** (8 màu Windows Phone) chọn trong Cài đặt.
Đổi là dựng lại ngay, không cần khởi động lại; chỉ kiểu đang dùng được dựng (không tốn RAM).

| | Windows Phone | iPhone |
|---|---|---|
| Màn hình khoá | giờ to góc dưới trái, lịch hẹn kế tiếp | giờ to giữa, thẻ thông báo |
| Màn hình chính | live tile (tự lật: thời tiết, lịch, tin, thẻ của server) | widget thời tiết + lịch, lưới icon, dock |
| App | nền đen, tiêu đề nhỏ + chữ mảnh lớn | nền sáng, danh sách bo góc |
| Kéo xuống | Action Center phẳng, màu nhấn | Control Center bo tròn |

- Khởi động và mỗi lần bật lại màn hình (BOOT, tự tắt màn) đều vào **màn hình khoá**; vuốt lên để mở.
- Trong app: **vuốt từ đáy lên** hoặc **vuốt từ mép trái sang phải** để về màn hình chính.
- Font chữ mảnh: Be Vietnam Pro Light 96 px (chỉ số và `: ° - /`) và 42 px (chữ thường tiếng Việt).

### Cập nhật qua mạng (OTA)

- Mỗi lần push lên `main`, CI build bản có số phiên bản tăng dần `2.6.<số lần chạy CI>` và đăng
  GitHub Release `jc4880p443-v2.6.N` (file `jc4880p443_2.6.N.bin` = app, kèm `.sha256`).
- Server (endpoint OTA `CONFIG_OTA_URL`) lấy release mới nhất, giữ file trên domain của mình và trả
  `{"firmware": {"version": "2.6.N", "url": "https://.../jc4880p443_2.6.N.bin"}}`.
- Robot kiểm tra lúc khởi động, rồi cứ 30 phút một lần khi không ai dùng (màn hình tắt, hoặc trợ lý
  đóng và 5 phút không chạm), và ngay lập tức từ menu nguồn → **Cập nhật phần mềm**. Có bản mới hơn
  thì tự tải, hiện màn hình "Đang cập nhật" rồi khởi động lại.
- Quay lại bản cũ khi bản mới lỗi: bản mới chỉ được giữ sau khi đã chạy 90 giây và kết nối được
  server; crash hay khởi động lại trước đó thì bootloader tự chạy lại bản trước.
- Nạp `merged-binary.bin` ở `0x0` xoá luôn NVS (Wi-Fi, giao diện, mã PIN...): chỉ dùng khi cứu máy,
  bình thường cập nhật bằng OTA.
- CI dùng ccache: các lần build sau nhanh hơn.
- Sau khi đã cập nhật OTA, robot có thể đang chạy ở phân vùng `ota_1`: nếu nạp tay thì dùng
  `merged-binary.bin` ở `0x0` (nạp `app.bin` ở `0x20000` sẽ không có tác dụng).
- Artifact CI giờ có thêm `xiaozhi.bin` (app) và `xiaozhi.elf` (để dịch địa chỉ khi crash).

### Chế độ lễ tân (mã PIN)

Khách chỉ dùng được các app; bảng kéo xuống, Cài đặt và menu nguồn hỏi mã PIN (4-8 số). Đúng mã thì
mở trong 2 phút (hoặc tới khi tắt màn hình); sai 5 lần thì chờ 30 giây. Bật trong Cài đặt →
**Chế độ lễ tân (PIN)** (đặt mã hai lần), hoặc admin đặt theo agent: profile `"kiosk_pin": "2468"`
(khi đó trên máy không tắt được).

### Giờ làm việc

Profile `"sleep": {"from": "18:00", "to": "07:00"}`: ngoài giờ, không ai chạm 1 phút thì màn hình tắt
(như bấm BOOT, trợ lý không nghe); chạm vào là sáng lại 1 phút; tới giờ mở cửa thì tự bật.

### Báo tình trạng về server

Mỗi lần kiểm tra OTA (lúc khởi động và 30 phút một lần), phần `board` trong thông tin gửi lên có thêm
`reset_reason` (`power_on`, `restart`, `crash`, `watchdog`, `brownout`...), `uptime_s`,
`free_internal`, `min_free_internal`, `free_psram`, `ui_style`, `kiosk`, `screen_off`.

### Biểu cảm khi nói

Khi trả lời, mặt robot theo cảm xúc server gửi: vui (mắt cong, má hồng), buồn (mắt thấp, khép hờ),
ngạc nhiên (mắt to), bối rối, suy nghĩ. Mở app có hiệu ứng mờ dần ngắn.

### Kéo xuống để làm mới (các app)

Trong Thời tiết, Lịch, Ghi chú, Tin tức: kéo danh sách xuống (khi đang ở đầu) quá ~90 px rồi thả.
Thời tiết: robot tự lấy lại từ Open-Meteo. Lịch / Ghi chú / Tin tức: robot gửi server MCP notification
`{"jsonrpc":"2.0","method":"notifications/refresh","params":{"app":"calendar"|"notes"|"news"}}`, server
trả lời bằng `self.home.set_events` / `set_notes` / `set_news`. Có dữ liệu mới trong 10 giây thì hiện
"Đã cập nhật", không thì "Chưa có gì mới".

### Phòng ồn, có nhạc

- Mỗi lượt nghe tối đa `LISTEN_MAX_MS` (15 giây): hết giờ thì robot gửi những gì đã nghe (trừ khi
  bật "Chạm để nói").
- "Chỉ nghe khi có người nhìn" (Cài đặt): ngoài từ đánh thức, khi đang nghe mà 4 giây không ai nhìn
  robot thì kết thúc hội thoại, dù tiếng ồn làm bộ phát hiện giọng nói vẫn bật.
- "Chạm để nói": chạm mặt robot để bắt đầu, chạm lần nữa để gửi — chắc chắn nhất khi rất ồn.
