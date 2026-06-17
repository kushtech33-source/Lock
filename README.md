# CCTV Auto Dialer Smart Lock Pro — Setup Guide

## Kya bana hai
- `ESP32_Firmware/SmartLockPro/SmartLockPro.ino` — ESP32 ka poora firmware
- `Android_App/MainActivity.kt` + `activity_main.xml` — custom app ke source files

## System kaise kaam karta hai
- Reed switch se door tamper detect hota hai (armed hone par)
- Tamper hone par: Telegram message + WhatsApp message (agar WiFi/internet chal raha hai) + SMS un saare saved numbers ko + sequentially 10 numbers tak auto-call (each number ko ~25 sec ring karke next pe move)
- WiFi down ho jaye to Telegram/WhatsApp skip ho jaata hai, SMS aur calls (GSM) hamesha chalte hain — yahi "WiFi + GSM Backup" hai
- Android app ESP32 ke local IP par HTTP se baat karta hai (Lock/Unlock/Arm/Disarm/Test Call/Numbers save)

---

## 1. Hardware Required
- ESP32 DevKit (WROOM-32)
- SIM900A GSM module + antenna + active SIM card (calling/SMS balance ke saath)
- **SIM900A ke liye alag 5V/2A (ya zyada) power supply** — ESP32 board se SIM900A ko power mat dena, current spike pe module reset ho jaayega
- Reed switch (magnetic door sensor)
- 5V relay module
- Electronic door lock / solenoid lock (12V, jo aapke relay se control hoga)
- Common ground: ESP32, SIM900A, aur external power supply — sabki GND ek saath jodni hai

## 2. Wiring
| ESP32 Pin | Connect To |
|---|---|
| GPIO 27 | Reed switch (dusra leg GND mein) |
| GPIO 26 | Relay module IN pin (lock control) |
| GPIO 16 (RX2) | SIM900A TX |
| GPIO 17 (TX2) | SIM900A RX (5V module hai to ek 10k+20k resistor divider lagana safe rahega) |
| GND | SIM900A GND + Relay GND + external supply GND (common) |

> Note: Agar ESP32 WROVER board use kar rahe ho (PSRAM wala), GPIO16/17 already PSRAM ke liye use hote hain — uss case mein code mein `SIM900_RX_PIN`/`SIM900_TX_PIN` ko GPIO 4/5 jaisa free pin kar dena.

## 3. Telegram Bot Setup
1. Telegram par `@BotFather` ko message karo, `/newbot` se naya bot banao, bot token mil jaayega
2. `@myidbot` ya `https://api.telegram.org/bot<TOKEN>/getUpdates` (apne bot ko ek message bhejne ke baad) se apna `chat_id` nikal lo
3. Firmware ke `TELEGRAM_BOT_TOKEN` aur `TELEGRAM_CHAT_ID` mein daal do

## 4. WhatsApp Alert Setup (CallMeBot - free)
1. Apne WhatsApp se CallMeBot ke number (+34 644 84 71 64) par exact ye message bhejo: `I allow callmebot to send me messages`
2. Reply mein ek API key milega
3. Firmware ke `CALLMEBOT_PHONE` (country code ke saath, + nahi lagana) aur `CALLMEBOT_APIKEY` mein daal do

> Real WhatsApp Business API paid/complex hai, isliye DIY projects ke liye CallMeBot common free approach hai.

## 5. ESP32 Firmware Upload (Arduino IDE)
1. Arduino IDE mein File > Preferences > "Additional Board URLs" mein ESP32 board package add karo (search "install ESP32 in Arduino IDE" agar pehli baar kar rahe ho)
2. `SmartLockPro.ino` file kholo
3. Top mein `WIFI_SSID`, `WIFI_PASSWORD`, `TELEGRAM_BOT_TOKEN`, `TELEGRAM_CHAT_ID`, `CALLMEBOT_PHONE`, `CALLMEBOT_APIKEY`, aur `defaultNumbers` (apne 10 numbers, comma se separate, +91 ke saath) edit karo
4. Board select karo "ESP32 Dev Module", correct COM port choose karo, Upload kar do
5. Serial Monitor (115200 baud) open karke WiFi IP address note kar lo — yahi IP Android app mein daalna hai

## 6. Android App Build (Android Studio)
1. Android Studio mein **New Project > Empty Views Activity > Kotlin** se naya project banao (name: SmartLockPro)
2. `app/src/main/java/<package>/MainActivity.kt` ko is repo ke `MainActivity.kt` se replace karo (package name line apne project ke hisaab se rakhna)
3. `app/src/main/res/layout/activity_main.xml` ko is repo ke `activity_main.xml` se replace karo
4. `app/build.gradle` (Module: app) ke dependencies mein ye line add karo:
   ```
   implementation("com.squareup.okhttp3:okhttp:4.12.0")
   ```
5. `AndroidManifest.xml` mein `<application>` tag ke andar ye attribute add karo (kyuki ESP32 plain HTTP use karta hai, HTTPS nahi):
   ```xml
   android:usesCleartextTraffic="true"
   ```
   aur `<manifest>` tag ke andar ye permission add karo:
   ```xml
   <uses-permission android:name="android.permission.INTERNET" />
   ```
6. Gradle sync karo, phone/emulator par Run kar ke test karo
7. APK banane ke liye: **Build > Build Bundle(s)/APK(s) > Build APK(s)**

## 7. Testing
- App khol ke ESP32 ka IP daal "Save IP" karo (same WiFi network par phone aur ESP32 dono hone chahiye)
- "Refresh Status" se connection check karo
- "Test Call" se ek number ko trigger call karo
- Reed switch ko door se alag karke (armed mode mein) tamper alert test karo

## Important Limitations
- SIM900A 2G module hai — apne area mein 2G coverage zaroor confirm kar lena, kuch telecom circles mein 2G phase-out ho raha hai
- Android app abhi sirf same local WiFi network par kaam karta hai. Ghar se bahar se control chahiye to router mein port-forwarding + DDNS setup karna padega (advanced step, chahiye to bata dena, alag se guide bana dunga)
- Auto-call sirf "ring karke notify" karta hai — do-tarfa audio (live sunna) ke liye SIM900A ke audio pins par mic/speaker circuit add karna padega
