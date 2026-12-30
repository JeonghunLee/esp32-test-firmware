# esp32-test-firmware

Test firmware for the ESP32, the ESP32-S3, and the virtual ESP32 (QEMU). It belongs to the [AI-driven Embedded Development Platform](https://github.com/JeonghunLee/AI-driven-Embedded-Development-Platform), where AI agents build, flash, and test boards on a Linux server.

**This repository is for practice:** a bug is put in on purpose, a test finds it, and a patch corrects it. The original source is in [`target_projects/esp32`](https://github.com/JeonghunLee/AI-driven-Embedded-Development-Platform/tree/main/target_projects/esp32) of the platform.

## What It Does

| Input on the UART | Answer |
|---|---|
| Nothing | `boot`, then `tick <number>` every second |
| Any data | The same data again |
| `!test <name>` | Starts a test: `memory`, `tasks`, `gpio`, `spi`, `wifi`, `radio`, `crash`, or `hang` |

## Branches

| Branch | Content |
|---|---|
| `main` | The firmware that works |
| `practice/*` | **With a bug on purpose. Do not use it** |

| Practice | Bug | Found by | Patch |
|---|---|---|---|
| `practice/echo-as-text` | Received data is sent back as text, so it stops at a zero byte | `CT-UART-002` | `PT-UART-001` |

The results are in [Patch Results](https://jeonghunlee.github.io/AI-driven-Embedded-Development-Platform/tests/patch-results.html).

## Build

It needs ESP-IDF 6.1.

```bash
idf.py set-target esp32      # or esp32s3
idf.py build
```

## License

[GPL-3.0](LICENSE)
