# departures-board [![License Badge](https://img.shields.io/badge/BY--NC--SA%204.0%20License-grey?style=flat&logo=creativecommons&logoColor=white)](https://creativecommons.org/licenses/by-nc-sa/4.0/)

This is an ESP32 based Departures Board replicating those at many UK railway stations (using data provided by National Rail's public API), London Underground Arrivals boards (using data provided by TfL) and UK wide bus stops (using data provided by bustimes.org). This implementation uses a 3.12" OLED display panel with SSD1322 display controller onboard, plus optional TTP223 touch sensor and DFPlayer audio board for spoken station announcements. Two speech-packs are included (male and female) providing spoken announcements for all National Rail stations. STL files are also provided for 3D printing the custom desktop case.

Pre-assembled departure boards are also available exclusively from our [store](https://store.gadec.co.uk).
<img src="./assets/depboardv4.jpg" style="display:block; margin:0 auto;"/>

A larger LED Matrix version of this project, also with audio station announcements, is available [here](https://github.com/gadec-uk/matrix-departures-board).

A model railway (00 gauge) version of this project is also available [here](https://github.com/gadec-uk/tiny-departures-board).

## Features
* All processing is done onboard by the ESP32 processor, no middleware servers
* Two speech-packs are included to provide station audio announcements for all 2600+ National Rail stations, plus common delay/cancellation reasons and safety & security announcements
* Support for user configurable touch sensor to switch modes / stations / wake from screensaver / mute audio etc
* Smooth animation matching the real departures and arrivals boards
* Displays up to the next 9 departures with scheduled time, platform number, destination, calling stations and expected departure time
* Optionally display the last reported location of a service
* Optionally only show services calling at a selected railway station
* Scheduler and Carousel modes to automatically switch between any combination of railway, tube and bus stops
* Displays Network Rail service messages
* Train information (operator, number of coaches etc)
* Displays coach formation diagrams, including coach numbers, seating class, toilet locations etc. (where provided by the train operating company)
* Displays up to the next 9 arrivals with time to station (London Underground mode)
* Optionally display the current location of the train (London Underground mode)
* TfL station and network service messages (London Underground mode)
* Optionally filter by tube line and direction
* In Bus mode, displays up to the next 9 departures with service number, destination, vehicle registration and schedule/expected time
* Optionally display RSS headline feeds with UK news, sports and rail news
* RSS Feed Editor to add your own custom headline feeds
* Fully-featured browser based configuration screens - choose any station on the UK rail network / London Tube & DLR network / UK Bus Stops
* Automatic firmware updates (optional)
* Displays the weather at the selected location (optional)
* Full-screen, Network SouthEast style station clock (optional)
* STL files provided for custom 3D printed case

![Image](./assets/modes.jpg)

## Quick Start

### What you'll need

1. An ESP32 D1 Mini board (or clone) - either USB-C or Micro-USB version with CH9102 recommended. For example, from [AliExpress](https://www.aliexpress.com/item/1005005972627549.html).
2. A 3.12" 256x64 OLED Display Panel with SSD1322 display controller onboard. For example, from [AliExpress](https://www.aliexpress.com/item/1005003091450549.html).
3. A 3D printed case using the [STL](https://github.com/gadec-uk/departures-board/tree/main/stl) files provided. If you don't have a 3D printer, you can use a 3D print service, local library or group.
4. Optionally, a TTP223 touch sensor (for easily switching modes / stations). For example, from [AliExpress](https://www.aliexpress.com/item/1005007850732859.html). If fitted, the touch sensor should be glued to the inside of one of the walls of the top part of the case with the *sensor* side against the case.
5. Optionally, a DFPlayer Mini audio board, mini speaker and microSD card (for spoken station announcements). See the [Audio Announcements](#audio-announcements) section below for more details on the hardware required and setting up the speech-packs.
6. For National Rail, the board supports using either the Rail Delivery Group feeds (recommended) or the legacy OpenLDBWS feed. Both feeds are free of charge and provide identical information but the legacy OpenLDBWS feed may be discontinued in the future and is no longer open for new registrations. To use the Rail Delivery Group feeds, you will need a [Live Departure Board 1.1](https://raildata.org.uk/dataProduct/P-d81d6eaf-8060-4467-a339-1c833e50cbbe/overview) consumer key and (optionally) a [Service Details 1.1](https://raildata.org.uk/dataProduct/P-4dec1247-d040-4290-80a4-639dfac54a92/overview) consumer key.
7. By default, weather data is sourced from Open-Meteo. If you prefer to use OpenWeather (which usually provides slightly more localised weather conditions) you will need an OpenWeather Map API token (these are also free, sign-up for a free developer account [here](https://home.openweathermap.org/users/sign_up)).
8. Some intermediate soldering skills.

A step-by-step guide to obtaining the API keys is available [here](https://departures-board.github.io/Departures-Board-API-Keys-Guide.pdf).

<img src="./assets/components.jpg" style="display:block; margin:0 auto;">

### Preparing the OLED display for 4-Wire SPI Mode

<img src="./assets/4wire.png" align="right">
As supplied, the display is usually shipped with 8-bit 80XX mode enabled. This needs to be changed to 4-Wire SPI mode by removing one link and adding another (the image shows where to make these changes on the rear of the circuit board).

### Wiring Guide

Solder the 4 SPI connections, plus power and ground. The wires **MUST** be soldered to the **BACK** of the ESP32 Mini board (the side without the components) to enable it to sit in place in the case. You can solder directly to the pins on the OLED screen or for the best fit (if you are a more experienced solderer) de-solder and remove the header pins and solder directly to the board. The OLED panels can also be sourced from suppliers without pins attached (on request). You cannot use Dupont connectors, they will not fit the custom case design.

| OLED Pin | ESP32 Mini Pin |
|:---------|:-------------:|
| 1 VSS | GND |
| 2 VCC_IN | 3.3v |
| 4 D0/CLK | IO18 |
| 5 D1/DIN | IO23 |
| 14 D/C# | IO5 |
| 16 CS# | IO26 |

#### Optional Components

If adding the optional touch sensor and/or audio components, connect as below. The case holds the DFPlayer board firmly by its pins, solder the connections to the top side of the DFPlayer board, not to the pin legs.

<table>
  <tr>
    <td valign="top" width="50%">
      <table>
        <thead>
          <tr>
            <th align="left">TTP223 Pin</th>
            <th align="center">ESP32 Mini Pin</th>
          </tr>
        </thead>
        <tbody>
          <tr>
            <td>1 GND</td>
            <td align="center">GND</td>
          </tr>
          <tr>
            <td>2 I/O</td>
            <td align="center">IO34</td>
          </tr>
          <tr>
            <td>3 VCC</td>
            <td align="center">3.3v</td>
          </tr>
        </tbody>
      </table>
    </td>
    <td valign="top" width="50%">
      <table>
        <thead>
          <tr>
            <th align="center">DFPlayer Pin</th>
            <th align="center">ESP32 Mini Pin</th>
          </tr>
        </thead>
        <tbody>
          <tr>
            <td align="center">GND</td>
            <td align="center">GND</td>
          </tr>
          <tr>
            <td align="center">VCC</td>
            <td align="center">VCC (5v)</td>
          </tr>
          <tr>
            <td align="center">RX</td>
            <td align="center">IO17</td>
          </tr>
          <tr>
            <td align="center">TX</td>
            <td align="center">IO22</td>
          </tr>
          <tr>
            <td align="center">BUSY</td>
            <td align="center">IO21</td>
          </tr>
        </tbody>
      </table>
    </td>
  </tr>
</table>

<img src="./assets/wiringv4.jpg" style="display:block; margin:0 auto;">

### Installing the firmware

The project uses the Arduino framework and the ESP32 v3.3.12 core. If you want to build from source, you'll need [PlatformIO](https://platformio.org). The software is designed for, and makes use of, a dual-core ESP32 processor. If you attempt to target and compile for a single core ESP32 variant the experience will be suboptimal at best.

The easiest way to install the firmware for the first time is to use the online web based installer [here](https://departures-board.github.io). You will need to use Chrome, Edge or Firefox as your browser as Safari does not support Web Serial.

Alternatively, you can download pre-compiled firmware images from the [releases](https://github.com/gadec-uk/departures-board/releases). These can be installed over the USB serial connection using [esptool](https://github.com/espressif/esptool). If you have python installed, install with *pip install esptool*. For convenience, a pre-compiled executable version for Windows is included [here](https://github.com/gadec-uk/departures-board/tree/main/esptool).

If the board is not recognised you are probably using a version with the CP2104 USB-to-Serial chip. Drivers for the CP2104 are [here](https://www.silabs.com/developer-tools/usb-to-uart-bridge-vcp-drivers?tab=downloads)

Attach the ESP32 Mini board via it's USB port and use the following command to flash the firmware:

```
esptool.py --chip esp32 --baud 460800 write_flash -z \
  0x1000 bootloader.bin \
  0xe000 boot_app0.bin \
  0x8000 partitions.bin \
  0x10000 firmware.bin
```

The tool should automatically find the correct serial port. If it fails to, you can manually specify the correct port by adding *--port COMx* (replace *COMx* with your actual port, e.g. COM3, /dev/ttyUSB0, etc.).

If using the pre-compiled esptool.exe version on Windows, save the esptool.exe and the four firmware (.bin) files to the same directory. Open a command prompt (Windows Key + R, type cmd and press enter) and change to the directory you saved the files into. Now type the following command on one line and press enter:
```
.\esptool --chip esp32 --baud 460800 write_flash -z 0x1000 bootloader.bin 0xe000 boot_app0.bin 0x8000 partitions.bin 0x10000 firmware.bin
```

Subsequent updates can be carried out automatically over-the-air or you can manually update from the Web GUI.

### First time configuration

WiFiManager is used to setup the initial WiFi connection on first boot. The ESP32 will broadcast a temporary WiFi network named "Departures Board", connect to the network and follow the on-screen instructions. You can also watch a video walk-through of the setup and configuration process below.

[![Departures Board Setup Video](./assets/setupvideo.jpg)](https://youtu.be/0q4fIEqPsvg)

Once the ESP32 has established an Internet connection, the next step is to enter your API keys (if you do not enter a National Rail token, the board will only operate in Tube and Bus modes). Finally, select a station location. Start typing the location name and valid choices will be displayed as you type.

### Web GUI

At start-up, the ESP32's IP address is displayed. To change the station or to configure other miscellaneous settings, open the web page at that address. The settings available are:
- **Board Mode** - switch between National Rail Departures, London Underground Arrivals or UK Bus Stops modes.
- **Station** - start typing a few characters of a station name and select from the drop-down station picker displayed (National Rail mode).
- **Only show services calling at** - filter services based on *calling at* location (National Rail mode - if you want to see the next trains *to* a particular station).
- **Only show these platforms** - filter services based on the platform they depart from. Note: there are many services for which platform number is not supplied, these would also be filtered out.
- **Add to Scheduler** - adds the current configured station/tube/bus stop to the scheduler (see schedule tab) to switch based on time of day.
- **Add to Carousel** - adds the current configured station/tube/bus stop to the carousel (see schedule tab) to switch views after a period of time.
- **Underground Station** - start typing a few characters of an Underground or DLR station name and select from the drop-down station picker displayed (London Underground mode).
- **Filter by Line** - select the desired underground line or all lines for all arrivals.
- **Filter by Direction** - select the desired direction or any direction for all arrivals.
- **Bus Stop ATCO code** - type the ATCO number of the bus stop you want to monitor (see [below](#bus-stop-atco-codes) for details).
- **Only show these Bus services** - filter buses by service numbers (enter a list of the service numbers, comma separated).
- **Recently verified ATCO codes** - quickly select from recently used bus stop ATCO codes.
#### Options tab ####
- **Day time brightness** - adjusts the brightness of the OLED screen during day time hours.
- **Night time brightness** - adjusts the brightness of the OLED screen during night time hours.
- **Day time / Night time** - Set the times for day time and night time settings.
- **Show the date on screen** - displays the date in the upper-right corner (useful if you're also using this as a desk clock).
- **Show current weather at station/bus stop** - optionally display weather conditions at the selected station or bus stop.
- **Include bus replacement services** - optionally include bus replacement services (National Rail mode).
- **Show station messages** - displays station and service messages (Rail and Tube modes).
- **Show service location** - displays the current location of the next tube train that is due to arrive (Tube mode).
- **Show platform numbers if available** - deselecting this option will hide platform numbers (National Rail).
- **Show service ordinal numbers** - displays "2nd","3rd","4th" etc. next to the service times (National Rail).
- **Show train formation diagrams** - displays coach formation (where provided by the train operating company)
- **Show service last seen location** - adds the last reported location and time of a service to the Calling at list (National Rail).
- **Include arrival times in Calling at list** - shows the estimated arrival times for each calling stop (National Rail).
- **Use taller font for primary rail service** - disabling this option will change the primary service line to display in the same format secondary services.
- **Wait for Calling at list to complete** - waits for the Calling at list to finish scrolling before changing the primary service.
- **Wait for Messages or RSS to complete** - waits for the current service message or RSS headline feed to finish scrolling before changing the primary service.
- **Maximum rail services to show** - select the maximum number of rail services that the board will cycle through.
- **Full screen clock if no train services** - displays the full screen, Network SouthEast style station clock if there are no scheduled services at the selected railway station.
- **Enable audio announcements** - Enables station audio announcements in Rail mode. Audio hardware and microSD card with speech-pack files must be present for this option to appear.
- **Day time audio volume** - Set the volume level for audio announcements during day time hours.
- **Night time audio volume** - Set the volume level for audio announcements during night time hours.
- **Announcer voice** - Select which station announcer you want to hear. Two speech-packs are provided: *"Andy"* and *"Ruth"*.
- **Limit announcement rate** - sets the minimum time between spoken announcements.
- **Enable "calling at" announcements** - The station announcements will include the full listing of calling stations for a service.
- **Enable security announcements** - Occasional safety and security announcements will be made.
- **Automatic firmware updates at startup** - automatically checks for AND installs the latest firmware from this repository when the system starts up.
- **Daily check for firmware updates** - when enabled, the system will check for and install any updates just after midnight if the board is powered on.
- **Overnight sleep mode (screensaver)** - if you're running the board 24/7, you select a time period for the screen to be off (or a screensaver or full screen clock to be shown).
- **Switch off display during sleep mode** - turns off the display completely during sleep mode, otherwise displays the date & time.
- **Full screen clock during sleep mode** - displays the full screen station clock during sleep mode.
#### Schedule tab ####
- **Enable scheduler** - automatically switches between views based on the configured time of each entry in the scheduler list below.
- **Enable carousel** - automatically switches between views based on the configured view time of each entry in the carousel list below.
#### Advanced Tab ####
- **Enable touch sensor** - a tap switches between configured modes (rail/tube/bus) or wakes from sleep. If the Scheduler or Carousel mode is active, a tap switch to the next location in the list. Obviously, do not enable this option if you have not installed a TTP223 touch sensor.
- **Wake from sleep by touch for** - if the board is in screensaver mode and the touch sensor is enabled, a tap will wake the board and it will remain awake for the selected number of minutes (the countdown timer resets on each tap).
- **Long tap action** - select what action to take for a long tap on the touch sensor.
- **Password protect web configuration** - when enabled, enter a username/password combination that will be required to make configuration changes in the web interface. **NOTE:** If you forget your username/password, the only way to recover is to factory reset your board (at the /factoryreset endpoint) or erase and reflash using the [web based installer](https://departures-board.github.io).
- **Flip the display 180°** - Rotates the display (the case design provides two different viewing angles depending on orientation).
- **Set custom hostname for this board** - change the hostname from the default "DeparturesBoard", useful if you are running multiple boards.
- **Custom (non-UK) time zone (only for clock)** - if you're not based in the UK you can set the clock to display in your local time zone (see [below](#custom-time-zones) for details).
- **Suppress calling at / information messages** - removes all horizontally scrolling text (much lower functionality but less distracting).
- **Increase API refresh rate** - Reduces the interval between data refreshes (National Rail mode).
- **Display RSS news headlines feed** - Displays the top headlines from the selected feed (Rail/Tube mode).
- **Prioritise RSS headlines feed** - Displays headlines before other network service messages.
- **Display departures offset by** - Displays future (or past) services offset by the selected time. This does not affect the clock display (Rail mode).
- **Rail data source** - Select which api feed should be used for National Rail mode (only feeds with api keys present are shown).

A drop-down menu (top-right) adds the following options:
- **Check for Updates** - manually checks for and optionally installs any updates to the firmware. Also displays the release notes of the latest firmware.
- **Edit API Keys** - view/edit your National Rail, OpenWeather Map and Transport for London API keys.
- **Edit RSS Feeds** - loads the RSS Feeds Editor where you can add/edit/delete custom headline feeds.
- **Show Board Display** - displays a snapshot of the board, updated every five seconds.
- **Test Audio Player** - runs a short diagnostic test of the audio hardware with performance rating.
- **Clear WiFi Settings** - deletes the stored WiFi credentials and restarts in WiFiManager mode (useful to change WiFi network).
- **Restart System** - restarts the board.

#### Other Web GUI Endpoints

A few other urls have been implemented, primarily for debugging/developer use:
- **/factoryreset** - deletes all configuration information, api keys and WiFi credentials. The entire setup process will need to be repeated.
- **/update** - for manual firmware updates. Download the latest binary from the [releases](https://github.com/gadec-uk/departures-board/releases). Only the **firmware.bin** file should be uploaded via */update*. The other .bin files are not used for upgrades. This method is *not* recommended for normal use and is *only* available when a password protection is enabled.
- **/info** - displays some basic information about the current running state.
- **/formatffs** - formats the filing system, erasing the configuration files (but not the WiFi credentials).
- **/dir** - displays a directory listing of the file system with the ability to view/delete files.
- **/upload** - upload a file to the file system.
- **/control** - an endpoint for automation. Takes optional parameters *sleep*, *clock* and *mute* - e.g. /control?sleep=1&clock=0 will force sleep mode and turn off the display completely. /control?sleep=0 will revert to normal operation. /control?mute=1 will mute audio and /control?mute=0 will unmute. Always returns current state as json. This endpoint does not require authentication, even if password protection is enabled.

### Bus Stop ATCO codes
Every UK bus stop has a unique ATCO code number. To find the ATCO code of the stop you want to monitor, go to [bustimes.org/search](https://bustimes.org/search) and type a location in the search box. Select the location from the list of places shown and then select the particular stop you want from the list. The ATCO code is shown on the stop information page. After entering the code in the Departures Board setup screen, tap the **Verify** button and the location will be shown confirming your selection. You must use the **Verify** button *before* you can save changes. Up to ten of the most recently verified ATCO codes are saved and can be selected from a dropdown list for quick access. The bustimes map and search facility are also embedded in the Bus mode configuration screen from firmware B2.3 onwards.

<img src="./assets/atcos.jpg" style="display:block; margin:0 auto;">

### Custom Time Zones
To set a custom time zone for the departure board clock, you will need to enter the POSIX time zone string for your location. Some examples are `CST6CDT,M3.2.0/2,M11.1.0/2` for Canada (Central Time) and `AEST-10AEDT,M10.1.0,M4.1.0/3` for Australia (Eastern Time). The easiest way to find the correct syntax is to ask your favourite AI chat engine *"What is the POSIX time zone string for ..."*. Note that changing the time zone only affects the clock (and date) display. Service times are *always* shown in UK time.

### Audio Announcements
Spoken station announcements are now supported by the Departures Board firmware using a DFPlayer Mini audio board with speech-packs stored on a microSD card. The DFPlayer Mini is all-in-one solution combining microSD card reader, mono audio amplifier and audio decoder/controller, it is a low-cost, easy upgrade for existing builds with all sd card operations and audio decoding handled by the DFPlayer board. However, there are many different clones of the DFPlayer Mini and not all clones are equally good at handling the almost 6000 individual MP3 files contained in the speech-packs. Briefly - when the ESP32 requests a track is played, the DFPlayer scans the FAT directory on the microSD card from the very first entry until it finds the requested file. The first files added to the card sit at the top of the FAT directory and play almost immediately, but files added last sit at the bottom of the directory, the DFPlayer has to sequentially read through almost 6000 directory entries to find the requested file and this introduces a playback delay (it's important to understand that it is the order in which files are physically copied to the sd card, not the alphabetical filenames, that affects the playback delay).

<table>
  <tr>
    <td valign="top" width="50%">

In testing, a DFPlayer Mini with a **TD5580A** controller chip had the lowest latency and is the recommended version for the Departures Board. These modules are often labeled **V0.5.1 HW-247A**.

Playback latency ratings of tested DFPlayer Mini clones:
      <table style="border:none">
        <thead>
          <tr>
            <th align="left">Module Markings</th>
            <th align="left">Controller</th>
            <th align="center">Performance</th>
          </tr>
        </thead>
        <tbody>
          <tr>
            <td>V0.5.1 HW247A</td>
            <td>TD5580A</td>
            <td align="center">Very Good</td>
          </tr>
          <tr>
            <td>MP3-TF-16P</td>
            <td>MH2024K</td>
            <td align="center">Average</td>
          </tr>
          <tr>
            <td>MP3-TF-16P V5.8.3</td>
            <td>JL AB2xxxx</td>
            <td align="center">Poor</td>
          </tr>
          <tr>
            <td>DFPlayer Mini</td>
            <td>YX5200-24SS</td>
            <td align="center">Poor</td>
          </tr>
        </tbody>
      </table>
  </td>
    <td valign="top" width="50%">
      <img src="./assets/dfplayer.jpg" width="100%">
    </td>
  </tr>
</table>

DFPlayer Mini boards rated as *average* should perform acceptably with speech-pack *"Andy"* but will have some noticable latency with speech-pack *"Ruth"*. Boards rated as *poor* should be avoided. You can run a performance test using the *Test Audio Player* option on the drop-down menu in the web configuration.

<img src="./assets/minispeaker.jpg" align="right" width="94" />You will also need a mini speaker, maximum size 30mm x 20mm (look for type **2030** or **3020** with 8ohm 2W or 4ohm 3W ratings) and a microSD card (maximum size 32Gb but much smaller cards are fine).

Prepare the microSD card by formatting as FAT32. The easiest way to load the Speech-Pack files to the card is by using the online web based updater [here](https://departures-board.github.io/speech-packs/). You will need to use a Chromium based browser such as Google Chrome, Microsoft Edge or Opera as Firefox and Safari do not support local File System access.

Alternatively, copy the speech-packs folder to your local disk. To ensure files are physically copied to the microSD card in the correct order, the recommended method is to the use the provided [copytosd.py](./speech-packs/copytosd.py) python script. The script takes two parameters, the path to the folder containing the files (default is *sdcard*) and the destination path (microSD card drive letter) - for example, assuming the current directory is your local copy of the speech-packs folder and D: is the drive letter assigned to the microSD card (Windows):
```
python3 copytosd.py -s sdcard -d D:/
```
or if using Linux and */media/jr/CAE7-F8EC* is the mount point for the microSD card:
```
python3 copytosd.py -s sdcard -d /media/jr/CAE7-F8EC/
```
The two speech-packs provided were generated using [Chatterbox AI](https://chatterboxai.net/) with public domain voice samples from [LibriVox](https://librivox.org/).

### Donating

<a href="https://buymeacoffee.com/gadec.uk"><img src="./assets/bmac.png" align="left" width="160" style="margin-right: 15px;" /></a>
This software is completely free for non-commercial use without obligation. If you would like to support me and encourage ongoing updates, you can [buy me a coffee!](https://buymeacoffee.com/gadec.uk)

### Licence
This work is licensed under **Creative Commons Attribution-NonCommercial-ShareAlike 4.0**. To view a copy of this licence, visit [https://creativecommons.org/licenses/by-nc-sa/4.0/](https://creativecommons.org/licenses/by-nc-sa/4.0/). Note: the terms of the licence prohibit commercial use of this work, this includes *any* reselling of the work (or derivatives) in kit or assembled form for commercial gain.
