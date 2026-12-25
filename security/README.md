# حزمة أمن Lailang — Security Pack

مكتبات أمن سيبراني دفاعية مكتوبة بـ Lailang نفسها، في مجلد `libs/`.
الاستعمال: `jib chabaka` (المكتبات كتتقلب في `.` و `./libs` و `~/.lailang/libs`).

> **تنبيه الاستعمال المصرح به:** هاد الأدوات مصاوبة باش تفحص وتحمي
> الأنظمة والشبكات ديالك، ولا اللي عندك إذن رسمي مكتوب باش تفحصهم.
> ما تستعملهمش ضد أنظمة ديال ناس آخرين بلا إذن.

## المكتبات

### 1. `libs/chabaka.lai` — الشبكات
| الدالة | شنو كتدير |
|---|---|
| `fahs_manfad(host, port, timeout_ms)` | واش المنفذ مفتوح؟ (`sah`/`ghalat`) |
| `msah_manafid(host, ports, timeout_ms)` | مسح قائمة منافذ → `[{port, khidma, maftouh, banner}]` |
| `msah_machhour(host)` | مسح 22 منفذ مشهور |
| `manafid_machhoura()` / `smiyat_khidma(port)` | قائمة المنافذ / اسم الخدمة |
| `jib_banner(host, port)` | أول سطر كيرسلو السيرفر |
| `manafid_maftouha(natija)` / `tba3_natijat_msah(natija)` | تصفية / طباعة النتيجة |
| `fahs_https(url)` | فحص HTTPS والشهادة → `{status, ok}` |

### 2. `libs/toghrat.lai` — تقييم الثغرات
| الدالة | شنو كتدير |
|---|---|
| `halil_msah(natija)` | تحليل المسح → `{noqta 0-100, mola7adat}` مع خطورة ونصيحة لكل منفذ خطير (Telnet/FTP/SMB/RDP/Redis/MongoDB...) |
| `taqrir_toghrat(natija)` | تقرير بالدارجة + نقطة الأمان |
| `fahs_headers(url)` / `taqrir_headers(url)` | فحص ترويسات أمان HTTP (HSTS, CSP, X-Frame-Options...) |
| `quwwat_kalimat_sirr(pw)` | قوة كلمة السر → `{noqta, mostawa, machakil}` |
| `fahs_madkhalat(nas)` / `madkhal_amin(nas)` | كشف أنماط SQLi/XSS في مدخلات تطبيقك |

### 3. `libs/antivirus.lai` — مضاد الفيروسات
| الدالة | شنو كتدير |
|---|---|
| `fahs_milaf_av(path)` | فحص ملف: بصمة SHA-256 ضد توقيعات معروفة (فيها EICAR test) + أنماط مشبوهة + entropy → `{halat: nqi/machbouh/khatir, asbab}` |
| `fahs_dossier_av(dossier)` | فحص مجلد كامل (كيدخل للمجلدات الداخلية) |
| `fahs_lista_av(paths)` | فحص قائمة ملفات |
| `hajr_milaf(path, dossier_hajr)` | حجر ملف خطير: نسخة `.quarantine` + تحييد الأصلي + سجل `hajr.log` |
| `taqrir_antivirus(natija)` | تقرير الفحص |

### 4. `libs/himaya.lai` — تقوية أمان الأنظمة
| الدالة | شنو كتدير |
|---|---|
| `siyasat_kalimat_sirr(pw)` | واش كلمة السر كتحترم السياسة؟ |
| `sawb_kalimat_sirr(tol)` | توليد كلمة سر قوية عشوائية |
| `token_amin(bytes)` | توكن آمن (hex) للجلسات/API |
| `hfed_baseline(paths, milaf)` / `tahqqaq_baseline(milaf)` | سلامة الملفات: بصمات مرجعية وكشف أي تبديل |
| `sajjel_mohawala(user, najah)` / `msmooh_b_dokhol(user)` | حد محاولات الدخول (قفل بعد 5) |
| `totp_daba(sirr)` / `tahqqaq_totp(sirr, code)` | تحقق بخطوتين TOTP (HMAC-SHA256، 6 أرقام) |

### 5. `libs/ittisal_amin.lai` — اتصال عكسي آمن
وكيل باين وبإذن صاحب الجهاز كيتصل بسيرفرك، كيتصادق بتوكن (HMAC)،
والرسائل مشفرة ChaCha20-Poly1305. الأوامر المسموحة غير
`ping` / `status` / `report` — **ما كاينش تنفيذ أوامر shell**.

| الدالة | شنو كتدير |
|---|---|
| `khadim_ittisal(port, token, amr, timeout_ms)` | جهة السيرفر: كيتسنى وكيل، كيتحقق من التوكن، كيرسل أمر مشفر |
| `wakil_ittisal(host, port, token, ism)` | جهة الجهاز: كيتصل، كيتصادق، كيجاوب على الأمر المسموح |

### 6. `libs/fakkh.lai` — مصيدة هجمات (Honeypot)
`fakkh_bda(port, max_ittisal, timeout_ms, log_path)` — منفذ وهمي
كيجبد محاولات الدخول وكيسجلها في log، بلا ما ينفذ حتى حاجة.

## ديمو كامل

```bash
./lailang security/demo_amniyat.lai
```

كيشغل الستة ديال المكتبات على localhost و `/tmp`: مسح منافذ، تقرير
ثغرات، فحص headers، أنتي فيروس كيكشف EICAR وكيحجرو، سلامة ملفات،
TOTP، وكيل مصادق ومشفر (وتوكن غلط كيترفض)، ومصيدة كتسجل محاولة.

## دوال جديدة في المحرك

تزادو في `src/stdlib_core_pro.cpp` باش المكتبات يخدمو:
`tcp_listen(port)`، `tcp_accept(id[, timeout_ms])`،
و `tcp_connect(host, port[, timeout_ms])` و `tcp_recv(id, n[, timeout_ms])`
ولّى عندهم timeout اختياري.
