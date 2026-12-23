# desk-buddy

A small cube clock with a face of its own. It gets happy, sleepy and grumpy, tells bad jokes and reminds me to drink water and go for a walk.

It started as a cheap weather clock. I replaced its software with my own version, so now it does what I want.

![The clock, Buddy, a water break and a walk break](assets/desk-buddy-main.png)

## Meet Buddy

The clock is the body and the screen is its face.

![Twelve of Buddy's moving faces](assets/buddy.gif)

- **64 moving scenes:** it laughs, cries, dances, falls in love, gets dizzy and turns into a cat.
- **Things to say:** jokes, true facts, silly questions and small thoughts.
- **Common sense:** scenes come at random but suit the moment. It rains on the screen when it rains outside, it gets hungry at lunch and it sleeps at night.
- **Good company:** it stays quiet while your focus timer runs.

You can let Buddy take turns with the other screens or keep it on all the time.

## What else it does

- **Clock and weather:** the time, the date and today's weather for your city.
- **Water and walk breaks:** every 45 minutes, the screen flashes and a funny message takes over for 5 minutes. Water and walks take turns, and the next round starts by itself.
- **Focus timer:** start it when you need quiet time. Your breaks wait until you finish.
- **And more:** photos, world clocks, a countdown to a date, a quote and a short status message.

![World clocks, a countdown, the focus timer and Buddy asleep](assets/desk-buddy-more.png)

## Setting it up

You set everything up from a web page that the clock itself provides. There is no app to install and no account to create. You can change the break times, write your own water and walk messages and choose which screens to show.

## Will it work on my clock?

It needs a cube clock with an **ESP8266** chip, **4 MB** of memory and a **1.54 inch, 240 x 240** screen. Mine was sold as the CAIDEN CAIG001. Many similar cubes look the same from outside but have a different chip, so check yours first (step 1 below).

There is no speaker, microphone or button, so all reminders are on the screen.

## How to install it

You need a USB cable that carries data and a computer with Python. These commands are for Linux.

> **Do not skip step 2.** It saves the software your clock came with. Without that copy, you may not be able to go back.

**1. Check the chip**

```bash
pip install esptool platformio
esptool --port /dev/ttyUSB0 flash-id
```

It should say **ESP8266** and **4MB**. If it says anything else, stop here.

**2. Save the original software** (about 7 minutes)

```bash
esptool --port /dev/ttyUSB0 -b 115200 read-flash 0 ALL stock-backup.bin
ls -l stock-backup.bin
```

The file should be exactly **4194304** bytes. If it is not, save it again before you go on.

Keep this file somewhere safe and private. It can contain your Wi-Fi password.

**3. Build and install desk-buddy**

```bash
git clone https://github.com/bhardwajAbhi/desk-buddy.git
cd desk-buddy
pio run -e esp12e
esptool --port /dev/ttyUSB0 -b 115200 erase-flash
esptool --port /dev/ttyUSB0 -b 115200 write-flash 0 .pio/build/esp12e/firmware.bin
```

**4. Connect it to your Wi-Fi**

1. The clock shows a Wi-Fi name, a Wi-Fi password and an admin password. Write down the admin password.
2. Join that Wi-Fi from your phone or computer and open `http://192.168.4.1`.
3. Sign in as `admin`, open the **Network** tab and choose your own Wi-Fi.
4. The clock restarts and shows its new address. Open that address in your browser to set up the rest.

## How to update it

After the first install, you do not need the cable.

1. Build the new version with `pio run -e esp12e`.
2. Open the clock's web page and sign in.
3. Go to **System**, then **Update**, and upload `.pio/build/esp12e/firmware.bin`.

## How to go back to the original software

```bash
esptool --port /dev/ttyUSB0 -b 115200 write-flash 0 stock-backup.bin
```

## Good to know

- **Stay on a network you trust.** The web page does not use HTTPS, so do not open it to the internet.
- **"Waiting for time" that never ends:** two quick restarts put the clock in recovery mode. Restart it once more and leave it on.
- **Five quick restarts erase your settings**, including the Wi-Fi.
- **Black is not perfectly black.** The screen has a light behind it, so lower the brightness if it looks gray.

## Thanks

desk-buddy is built on the work of others:

- [mini-display](https://github.com/Harshit-Pratap-Singh/mini-display) by Harshit Pratap Singh, the project I started from. Its page also has the full technical details.
- [geekmagic-tv-esp8266](https://github.com/iodn/geekmagic-tv-esp8266), the project mini-display started from.
- [TFT_eSPI](https://github.com/Bodmer/TFT_eSPI), [TJpg_Decoder](https://github.com/Bodmer/TJpg_Decoder) and [ArduinoJson](https://github.com/bblanchon/ArduinoJson).
- [Open-Meteo](https://open-meteo.com/) for the free weather data.

## License

MIT. See [LICENSE](LICENSE).
