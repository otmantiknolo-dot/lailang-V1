# LaidSketch — Lailang Arduino IDE (Desktop)

تطبيق سطح مكتب بحال **Arduino IDE**، ولكن كتكتب فيه بـ **Lailang** بالدارجة،
والباكند كيحوّل الكود مباشرة لـ **Arduino C/C++** (`.ino`).

![style](https://img.shields.io/badge/Lailang-8.0-39ff88)

## كيفاش تشغلو

خاصك غير **Python 3** (tkinter كيجي معاه في أغلب الأنظمة) و binary ديال `lailang` مبني:

```bash
# 1) بني lailang في جذر المشروع
cd ..
make

# 2) شغل التطبيق
cd laidsketch
python3 laidsketch.py
```

إلا كان `lailang` في بلاصة أخرى: `LAILANG_BIN=/path/lailang python3 laidsketch.py`

## شنو فيه

- محرر كود بأرقام الأسطر وتلوين برمجي لكلمات Lailang (دارجة/إنجليزية/فرنسية)
- زر **✓ Verify / Hawwel l C**: كيحوّل ويوريك كود C المتولد
- زر **➜ Upload**: كيرفع للوحة عبر `arduino-cli` إلا كان مثبّت
- اختيار اللوحة: Uno / Nano / Mega / Leonardo / ESP32 / ESP8266
- اختيار منفذ USB (port) مع زر تحديث
- فتح/حفظ ملفات `.lai` — والحفظ كيكتب حتى `.ino` جنبو
- أمثلة جاهزة في `sketches/` (blink, servo+lcd)

## كيفاش خدام الباكند

التحويل الحقيقي كيديرو binary ديال Lailang نفسه، بنفس المترجم ديال
`arduino_ino`/`arduino_hawwel` في `src/stdlib_arduino.cpp`:

```bash
lailang arduino sketch.lai --board uno            # يطبع C في stdout
lailang arduino sketch.lai -o sketch.ino --board esp32
```

`backend.py` غير كيلقى الـ binary وكيعيط ليه، وكيتحقق من بنية الناتج
(`setup()`/`loop()`)، وإلا كان `arduino-cli` مثبّت كيدير compile حقيقي وupload.

## مثال

```python
led = 13

dalla ibda():              # = void setup()
    pin_mode(led, "khrej")  # = pinMode(led, OUTPUT)

dalla dawr():              # = void loop()
    kteb_raqmi(led, "ch3el")  # = digitalWrite(led, HIGH)
    tsenna(1000)              # = delay(1000)
    kteb_raqmi(led, "tfi")
    tsenna(1000)
```

الدوال المتاحة: `pin_mode`, `kteb_raqmi`, `qra_raqmi`, `kteb_tanazuri`,
`qra_tanazuri`, `tsenna`, `tsenna_micro`, `serial_bda`, `tba3` (Serial.println),
`servo_rbet/zawiya`, `masafa` (ultrasonic), `lcd_bda/kteb/msa7/mawd3`,
`dht_bda/harara/rotoba`.
