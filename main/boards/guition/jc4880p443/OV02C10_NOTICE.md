# OV02C10 camera driver – sources and licenses

- `ov02c10_sensor.inc` (built via `ov02c10_camera.c`), `ov02c10*.h`: from https://github.com/sullb/esphome-p4-csi-camera (MIT, copyright 2026 sullb),
  which is based on the OV02C10 driver in Guition's JC4880P443C SDK copy of Espressif's esp_cam_sensor
  (Apache-2.0 headers kept in the files).
- `ipa/ov02c10_p4_eco4.json`, `ipa/ov02c10_p4_eco5.json`: Espressif's `sc2336_default_p4_eco4/eco5.json`
  from esp_cam_sensor (Apache-2.0), renamed to OV02C10 as a starting image tuning. Not tuned for this sensor.

## MIT License (sullb/esphome-p4-csi-camera)

MIT License

Copyright (c) 2026 sullb

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## Local changes

- 2026-12-04: `V4L2_CID_EXPOSURE` now sets real exposure in lines (0x3501/0x3502, range 4..VTS-8, default 1000)
  instead of an AE-target value, and the ISP info carries `tline_ns`, as esp_video's ISP pipeline expects.
- 2026-12-04: anti-flicker set to "none" in both tunings: esp_ipa_agc requires sensor gain control for any other mode,
  and this driver controls exposure only.
