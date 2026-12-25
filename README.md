# Lailang 8.0 (Apex Production Edition)

**Lailang** هي لغة برمجة سريعة مبنية بلغة **C++20**، تهدف إلى تسهيل البرمجة بالدارجة المغربية بحروف لاتينية مع قوة وأداء قريب من C++، بدون الحاجة إلى إعدادات معقدة أو كارت شاشة (GPU).

- **الموقع الرسمي ومحرر الويب (WebAssembly):** https://otmantiknolo-dot.github.io/lailang-V1/
- **مستودع الحزم والمكتبات (`lailang-hub`):** https://github.com/otmantiknolo-dot/lailang-hub
- **تطبيق الأندرويد (`Laidroid`):** https://github.com/otmantiknolo-dot/Laidroid

---

## ماذا يمكنك أن تبني بـ Lailang؟

1. **الذكاء الاصطناعي (`Lailang AI`):** بناء وتدريب شبكات عصبية مباشرة على الـ CPU بسرعة عالية باستخدام **Adam Optimizer** ودوال تفعيل حديثة (`tanh`, `relu`, `sigmoid`, `gelu`) مع حفظ واسترجاع النماذج (`.laimodel`).
2. **قواعد البيانات (`SQLAING`):** قاعدة بيانات مدمجة وسريعة لتخزين البيانات والبحث فيها بدون تثبيت خادم خارجي.
3. **الويب والتشفير والأمن:** إنشاء خوادم HTTP متعددة المسارات، التعامل مع الشبكات، وتشفير البيانات عبر `sha256` و `b64_encode`.
4. **الألعاب (`laigame`):** محرك ألعاب 2D مدمج وسهل الاستخدام.
5. **البرمجة الكائنية (`OOP`) والمشاريع الاحترافية:** دعم الكلاسات (`klas`)، الدوال (`dalla`)، التوازي (`tawazi`)، وبناء ملفات تنفيذية مستقلة (`build`) أو حزم مشفرة (`.laic`).
6. **تعمل في كل مكان:** Linux (PC)، المتصفح (WebAssembly)، و Android (عبر تطبيق `Laidroid`).

---

## طريقة التثبيت (Linux / Kali / Ubuntu)

> **ملاحظة:** أمر `git clone` يحمل الكود المصدري فقط، لذلك يجب تشغيل `./install.sh` لترجمة وتثبيت أمر `lailang` على جهازك.

```bash
git clone https://github.com/otmantiknolo-dot/lailang-V1.git
cd lailang-V1
chmod +x install.sh
./install.sh
```

للتأكد من نجاح التثبيت:

```bash
lailang --version
```

---

## أوامر سطر الأوامر (CLI)

| الأمر | الوظيفة |
|---|---|
| `lailang` | فتح الوضع التفاعلي (REPL) |
| `lailang app.lai` | تشغيل ملف Lailang |
| `lailang build app.lai -o my_app` | بناء ملف تنفيذي مستقل |
| `lailang pack lib.lai -o lib.laic` | تشفير وحدة إلى صيغة `.laic` بدون الكود المصدري |
| `lailang test tests.lai` | تشغيل الاختبارات (`test_*` و `ta2akkod()`) |
| `lailang arduino sketch.lai -o sketch.ino --board uno` | تحويل سكيتش Lailang مباشرة إلى Arduino C/C++ |
| `lailang --version` | عرض نسخة Lailang |

---

## شرح سريع للغة مع أمثلة

### 1. الأساسيات والدوال والكلاسات

```python
# التعليقات تبدأ برمز #
klas Shakhs:
    dalla init(self, smiya):
        self.smiya = smiya

    dalla sellem(self):
        tba3("Salam", self.smiya, "!")

p = Shakhs("Othmane")
p.sellem()

dalla jama3(a, b):
    rja3 a + b

natija = jama3(10, 25)
ila natija > 20:
    tba3("Kbir:", natija)
awla:
    tba3("Sghir:", natija)
```

### 2. قاعدة البيانات المدمجة `SQLAING`

```python
db = sqlaing_ftah("/tmp/demo.db")
sqlaing_table(db, "talabat")

sqlaing_zid(db, "talabat", {"area": 60, "rooms": 2, "price": 45})
sqlaing_zid(db, "talabat", {"area": 120, "rooms": 4, "price": 110})

kolchi = sqlaing_jib(db, "talabat", {})
tba3("Adad d-records:", tol(kolchi))
```

### 3. الذكاء الاصطناعي `Lailang AI`

```python
model = ai_namodaj([2, 8, 1], "tanh")
X = [[0, 0], [0, 1], [1, 0], [1, 1]]
Y = [[0], [1], [1], [0]]

stats = ai_darreb(model, X, Y, 600, 0.03)
tba3("Loss:", stats["loss"], "Waqt:", stats["time"], "s")
tba3("Pred [1, 0]:", ai_tawaqqa3(model, [1, 0]))

ai_hfed(model, "/tmp/xor.laimodel")
m2 = ai_jib("/tmp/xor.laimodel")
tba3("Diqqa (MSE):", ai_diqqa(m2, X, Y))
```

### 4. التشفير (`SHA-256`)

```python
sig = sha256("Lailang8-Secure-" + nas(12345))
tba3("SHA-256:", sig)
```

---

## أمثلة مشاريع (`examples/`)

ستة مشاريع نقية وجاهزة للتشغيل:

| الملف | المشروع |
|---|---|
| `01_ala_hisab.lai` | آلة حاسبة + جدول الضرب |
| `02_todo_sqlaing.lai` | قائمة مهام بقاعدة بيانات SQLAING |
| `03_server_web.lai` | سيرفر ويب + API (http://localhost:8080) |
| `04_risala_sirriya.lai` | تشفير رسالة سرية ChaCha20-Poly1305 |
| `05_daka_istina3i_xor.lai` | شبكة عصبية كتتعلم XOR |
| `06_arduino_blink.lai` | سكيتش أردوينو مكتوب بـ Lailang |

## LaidSketch — تطبيق سطح مكتب للأردوينو

مجلد `laidsketch/` فيه IDE بحال Arduino IDE: كتكتب بـ Lailang
(`dalla ibda` / `dalla dawr`) والباكند كيحوّل مباشرة لـ Arduino C.
التشغيل: `python3 laidsketch/laidsketch.py` (التفاصيل في `laidsketch/README.md`).

## حزمة الأمن السيبراني (`libs/` + `security/`)

مكتبات دفاعية مكتوبة بـ Lailang: `chabaka` (مسح منافذ وشبكات)،
`toghrat` (تقييم ثغرات وترويسات أمان وقوة كلمات السر)،
`antivirus` (فحص ملفات بالبصمات والأنماط + حجر)،
`himaya` (سياسات كلمات السر، سلامة الملفات، حد محاولات الدخول، TOTP)،
`ittisal_amin` (وكيل مصادق ومشفر لإدارة أجهزتك)،
و `fakkh` (مصيدة هجمات). الديمو الكامل:
`./lailang security/demo_amniyat.lai` — التفاصيل في `security/README.md`.
الاستعمال المصرح به فقط: افحص أنظمتك ولا اللي عندك إذن رسمي لفحصهم.

## إضافة VS Code

لتفعيل التلوين البرمجي والإزاحة التلقائية لملفات `.lai`، يوجد مجلد `vscode-lailang/` داخل المستودع.

## الترخيص

مفتوح المصدر تحت رخصة **MIT**.

---

## English

**Lailang 8.0** is a fast C++20 programming language you can write in Moroccan
Darija, English, or French interchangeably (`ila|if|si`, `dalla|def|fonction`,
`tba3|print|ecrire`), with Python-style indentation. Built in: HTTPS/web server,
ChaCha20-Poly1305 crypto, SQLAING database, SIMD FP32 tensor AI engine
(attention, RoPE, SwiGLU, AdamW, safetensors), C/C++ FFI, Arduino/ESP
transpilation, a bytecode VM, the Laidroid Android IDE, and a Web IDE.

### Install (one line)

```bash
curl -fsSL https://raw.githubusercontent.com/otmantiknolo-dot/lailang-V1/main/install.sh | bash
```

### Quickstart

```lailang
dalla salam(ism, tahiya="Salam"):
    tba3(tahiya + " " + ism)

salam("Youssef")
salam(ism="Sara", tahiya="Marhba")
```

Run it: `lailang script.lai` (bytecode VM by default, imports included) · tree-walk interpreter: `lailang --no-vm script.lai`
(imports still use the interpreter) · shell builtin `amri()` is disabled by
default for safety; enable explicitly with `lailang --allow-shell script.lai`.

- Site / Web IDE: https://otmantiknolo-dot.github.io/lailang-V1/
- Android app: https://github.com/otmantiknolo-dot/lailang-V1/releases/latest/download/Laidroid.apk
- License: MIT
