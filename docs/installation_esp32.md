# ESP32 Installation Instructions
2. You need Visual Studio Code with PlatformIO installed to build and upload the code to the ESP32.
1. **Open the Project**
   Open the `esp/wordclock/` directory in PlatformIO.
1. **Configuration**

   Make a copy of `esp/wordclock/src/config.h.example` and rename it to `esp/wordclock/src/config.h`.

   You need to set there the WiFi SSID and password, and the time zone.

   The time zone is set with `TIMEZONE` as a POSIX TZ string, which holds both the UTC offset and the rules for when daylight saving time starts and ends. The example is set for Poland (`CET-1CEST,M3.5.0,M10.5.0/3`, also correct for most of the EU). Look up the string for your zone in [this list](https://github.com/nayarsystems/posix_tz_db/blob/master/zones.csv).
1. Connect your Word Clock following the [device build instructions](device_build.md).
1. Make sure that you have the ESP32 board selected in the `platforn.ini` configuration.
1. **Upload the Code**
   Connect your ESP32 board to your computer and upload the code using the PlatformIO upload button.