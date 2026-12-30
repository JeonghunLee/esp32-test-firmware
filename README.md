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

| Practice | Bug | Found by |
|---|---|---|
| [`practice/echo-as-text`](https://github.com/JeonghunLee/esp32-test-firmware/commits/practice/echo-as-text/) | Received data is sent back as text, so it stops at a zero byte | `CT-UART-002` |
| [`practice/echo-without-end`](https://github.com/JeonghunLee/esp32-test-firmware/commits/practice/echo-without-end/) | The last byte of each answer is missing | `CT-UART-002` |
| [`practice/echo-ascii`](https://github.com/JeonghunLee/esp32-test-firmware/commits/practice/echo-ascii/) | The highest bit of each byte is lost | `CT-UART-002` |
| [`practice/echo-small-buffer`](https://github.com/JeonghunLee/esp32-test-firmware/commits/practice/echo-small-buffer/) | Only the first 32 bytes of 64 come back | `CT-UART-002` |
| [`practice/echo-line-ends`](https://github.com/JeonghunLee/esp32-test-firmware/commits/practice/echo-line-ends/) | Every `\r` (0x0d) is missing | `CT-UART-002` |
| [`practice/echo-idle-line`](https://github.com/JeonghunLee/esp32-test-firmware/commits/practice/echo-idle-line/) | Every byte 0xff is missing | `CT-UART-002` |
| [`practice/tick-period`](https://github.com/JeonghunLee/esp32-test-firmware/commits/practice/tick-period/) | The tick comes every 1.1 seconds | `CT-UART-003` |
| [`practice/tick-count-twice`](https://github.com/JeonghunLee/esp32-test-firmware/commits/practice/tick-count-twice/) | Every second number is missing | `CT-UART-003` |
| [`practice/tick-missing`](https://github.com/JeonghunLee/esp32-test-firmware/commits/practice/tick-missing/) | Every fourth tick is not printed | `CT-UART-003` |
| [`practice/tick-uneven`](https://github.com/JeonghunLee/esp32-test-firmware/commits/practice/tick-uneven/) | The time between two ticks changes | `CT-UART-003` |

Each branch has one commit with the bug, and after the approval one with the patch. Which `PATCH_ID` belongs to it is in the table **Patches and Commits**.

The results are in [Patch Results](https://jeonghunlee.github.io/AI-driven-Embedded-Development-Platform/tests/patch-results.html).

## Build

It needs ESP-IDF 6.1.

```bash
idf.py set-target esp32      # or esp32s3
idf.py build
```
