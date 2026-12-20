# Thread Pool – Çok İş Parçacıklı Üretici–Tüketici Sistemi

C dili ve POSIX thread'leri (pthread) ile yazılmış, yapılandırma dosyasıyla yönetilen çok iş parçacıklı bir **üretici–tüketici** sistemi. Üreticiler, tüketiciler ve bir tampondan alıp diğerine aktaran **aktarıcılar**, paylaşılan iki **sınırlı tampon** (A ve B) üzerinde eşzamanlı çalışır. Sistem mutex ve semaforlarla senkronize edilir. Ayrı bir izleyici thread, **bekleme grafiği (wait-for graph)** ile kilitlenmeleri tespit edip çözer. Programın sonunda ayrıntılı bir **performans özeti** üretilir.

---

## İçindekiler

- [Grup Üyeleri](#grup-üyeleri)
- [Özellikler](#özellikler)
- [Gereksinimler](#gereksinimler)
- [Derleme](#derleme)
- [Çalıştırma](#çalıştırma)
- [Yapılandırma Dosyası Formatı](#yapılandırma-dosyası-formatı)
- [Deneyler](#deneyler)
- [Çıktılar ve Loglama](#çıktılar-ve-loglama)
- [Mimari ve Modüller](#mimari-ve-modüller)
- [Senkronizasyon Tasarımı](#senkronizasyon-tasarımı)
- [Kilitlenme Tespiti ve Kurtarma](#kilitlenme-tespiti-ve-kurtarma)
- [Performans Metrikleri](#performans-metrikleri)
- [Birim Testi](#birim-testi)
- [Dizin Yapısı](#dizin-yapısı)
- [Rapor](#rapor)

---

## Grup Üyeleri

**Grup adı:** Thread Pool

| Üye | Sorumluluk |
| --- | --- |
| **Rüveyda Arslan** (Üye 1) | Sınırlı tampon, mutex/semafor senkronizasyonu, loglama modülü, Makefile ve depo yapısı |
| **Elif Sena Sönmez** (Üye 2) | Yapılandırma ayrıştırıcısı, üretici/tüketici/aktarıcı thread'ler, ana program, deney yapılandırmaları |
| **Rümeysa Ceran** (Üye 3) | Kilitlenme izleyicisi ve Deney 3 senaryosu, performans metrikleri |

---

## Özellikler

- **Yapılandırılabilir sistem:** Tampon boyutları, çalışma süresi, thread'lerin türü, bağlantıları ve periyotları bir metin dosyasından okunur. Kod değiştirmeden farklı senaryolar çalıştırılabilir.
- **Sınırlı dairesel tampon:** Ekleme, çıkarma ve dolu/boş kontrolü yapılır. Tampon doluysa üretici, boşsa tüketici bekler.
- **Aktarıcı thread'ler:** Bir tampondan tüketip başka bir tampona üreten thread'ler (`B>C3>A`) ile veri hatları (pipeline) kurulabilir.
- **Doğru senkronizasyon:** Her tampon için bir mutex ve iki semafor (*boş yer*, *dolu yer*) kullanılır. Kapanış güvenlidir.
- **Kilitlenme tespiti:** Bekleme grafiği üzerinde DFS ile döngüsel bekleme, bloke olmuş thread'ler, kaynak çekişmesi ve sistemin ilerlememesi tespit edilir.
- **Kurtarma:** Kilitlenmedeki thread'lerden biri *kurban* seçilip geri çekilir, sistem çalışmaya devam eder.
- **Thread-safe loglama:** Tüm olaylar zaman damgası ve thread kimliğiyle hem ekrana hem dosyaya yazılır.
- **Performans ölçümü:** Verim, ortalama bekleme, bloke süreleri, kilitlenme sıklığı ve CPU kullanımı ölçülür.
- **Hata yönetimi:** Hatalı yapılandırma satırları, satır numarasıyla birlikte anlaşılır mesajlarla raporlanır.
- **Sinyal desteği:** Program `Ctrl+C` (SIGINT) veya SIGTERM ile kesilirse kontrollü şekilde kapanır ve yine performans özetini yazar.

---

## Gereksinimler

- Linux veya Windows'ta **WSL (Ubuntu)**
- `gcc`, `make` (Ubuntu'da `build-essential` paketi)
- POSIX thread kütüphanesi (pthread, Linux'ta varsayılan olarak gelir)

Ubuntu / WSL kurulumu:

```bash
sudo apt update
sudo apt install -y build-essential git
```

Windows kullanıyorsanız WSL kurmak için PowerShell'i **yönetici olarak** açıp şu komutu çalıştırın, ardından bilgisayarı yeniden başlatın:

```powershell
wsl --install -d Ubuntu-24.04
```

---

## Derleme

Proje kök dizininde:

```bash
make          # projeyi derler, "threadpool" çalıştırılabilir dosyasını üretir
make clean    # build/ klasörünü ve çalıştırılabilir dosyayı siler
make run      # derler ve configs/ornek.txt ile çalıştırır
```

Makefile, `src/` ve `src/common/` altındaki tüm `.c` dosyalarını otomatik bulur, nesne dosyalarını `build/` klasörüne koyar ve `-Wall -Wextra -pthread` bayraklarıyla derler. Proje **hiç uyarı vermeden** derlenir.

---

## Çalıştırma

```bash
./threadpool [yapılandırma_dosyası]
```

Yapılandırma dosyası verilmezse `configs/ornek.txt` kullanılır.

Örnekler:

```bash
./threadpool                          # PDF'teki örnek yapılandırma (20 sn)
./threadpool configs/deney1.txt       # Deney 1 – düşük yük (60 sn)
./threadpool configs/deney3.txt       # Deney 3 – kilitlenme senaryosu (60 sn)

# Çıktıyı dosyaya kaydetmek için:
./threadpool configs/deney2.txt > outputs/deney2_cikti.txt
```

Program, yapılandırmadaki `t` süresi dolunca kendiliğinden kapanır. Daha önce durdurmak için `Ctrl+C` kullanılabilir.

---

## Yapılandırma Dosyası Formatı

Yapılandırma dosyası düz metindir. Her satır bir tanım içerir. `//` ile başlayan kısımlar yorumdur ve satır sonunda da kullanılabilir. Boş satırlar yok sayılır.

| Satır | Anlamı |
| --- | --- |
| `A[22]` | A tamponunun boyutu 22 |
| `B[12]` | B tamponunun boyutu 12 (B kullanılmayacaksa yazılmaz) |
| `t:20` | Program 20 saniye çalışır |
| `deadlock:1` | *(İsteğe bağlı)* Deney 3 kilitlenme modunu açar (`0` veya `1`) |
| `P1>A` | `P1` bir üreticidir, A tamponuna üretir |
| `A>C1` | `C1` bir tüketicidir, A tamponundan tüketir |
| `B>C3>A` | `C3` bir aktarıcıdır: B'den tüketir, A'ya üretir |
| `P1:2` | `P1` her 2 ms'de bir çalışır |
| `C1:2` | `C1` her 2 ms'de bir çalışır (hesaplama süresi) |

### Örnek (`configs/ornek.txt`)

```text
A[22]       // paylaşılan A tamponunun boyutu
B[12]       // paylaşılan B tamponunun boyutu
t:20        // uygulama 20 sn sonra sonlanır
P1>A        // P1, A üretir
P2>A
P3>B        // P3, B üretir
A>C1        // C1, A tüketir
B>C2
B>C3>A      // C3, B tüketir ve A üretir
P1:2        // P1 her 2 ms'de bir üretir
P2:3
P3:2
C1:2        // C1 her 2 ms'de bir tüketir
C2:3
C3:2
```

### Doğrulama kuralları

Ayrıştırıcı aşağıdaki durumlarda programı **başlatmaz** ve hatayı satır numarasıyla bildirir:

| Hata | Örnek mesaj |
| --- | --- |
| Anlaşılamayan satır | `Hata (Satır 4): Satır anlaşılamadı -> 'X>Y>Z>W'` |
| Sıfır/negatif tampon boyutu | `Hata (Satır 1): Geçersiz tampon tanımı -> 'A[0]'` |
| Sıfır/negatif çalışma süresi | `Hata (Satır 2): Çalışma süresi pozitif olmalıdır -> 't:0'` |
| Sıfır/negatif periyot | `Hata (Satır 6): Geçersiz thread periyodu -> 'P1:-5'` |
| Aynı kimliğin iki kez tanımlanması | `'P1' üreticisi birden fazla kez tanımlanmış` |
| Tanımlanmamış tampona erişim | `'P1' thread'i tanımlanmamış B tamponunu kullanıyor.` |
| Periyodu tanımlanmamış thread | `'P1' thread'inin çalışma periyodu (örn. P1:10) tanımlanmamış.` |
| Bağlantısı tanımlanmamış thread | `'C9' thread'inin yönlendirmesi (örn. P1>A) tanımlanmamış.` |
| 3'ten az thread | `En az 3 thread tanımlanmalıdır (mevcut: 2).` |
| Dosya bulunamadı | `'configs/yok.txt' yapılandırma dosyası açılamadı.` |

En fazla **64 thread** tanımlanabilir.

---

## Deneyler

Şartnamede tanımlanan beş deneyin yapılandırmaları `configs/` klasöründedir. Her deney **60 saniye** sürer.

| Deney | Dosya | Üreticiler | Tüketiciler / Aktarıcılar | Tamponlar | Amaç |
| --- | --- | --- | --- | --- | --- |
| 1 – Düşük yük | `deney1.txt` | 2 × 10 ms | 2 × 10 ms | A[6] | Temel doğruluk |
| 2 – Yüksek yük | `deney2.txt` | 10 × 10 ms | 10 × 10 ms | A[20] | Ölçeklenebilirlik |
| 3 – Kilitlenme | `deney3.txt` | 4 × 10 ms | 4 aktarıcı (A↔B) + 1 tüketici, 10 ms | A[5], B[5] | Kilitlenme oluşturma, tespit ve kurtarma |
| 4 – Darboğaz | `deney4.txt` | 4 × 50 ms | 10 × 10 ms | A[5] | Yavaş üretici, hızlı tüketici |
| 5 – Döngüsel bağımlılık | `deney5.txt` | 2 × 100 ms | 2 aktarıcı A→B, 6 aktarıcı B→A, 2 tüketici | A[5], B[5] | A → B → A döngüsü |

Tüm deneyleri sırayla çalıştırıp çıktılarını kaydetmek için (yaklaşık 5 dakika sürer):

```bash
make
for i in 1 2 3 4 5; do
    ./threadpool configs/deney$i.txt > outputs/deney${i}_cikti.txt
done
```

### Sonuç özeti

| Deney | Verim (öğe/sn) | Ort. bekleme (ms) | En uzun bloke (ms) | Kilitlenme | Kaynak çekişmesi | CPU |
| --- | --- | --- | --- | --- | --- | --- |
| 1 – Düşük yük | 195,6 | 0,02 | 1,6 | 0 | 1 | %3,1 |
| 2 – Yüksek yük | 981,9 | 0,01 | 4,2 | 0 | 4 | %10,0 |
| 3 – Kilitlenme | 4,5 | 407,90 | 7 246,0 | 199 (198/dk) | 2 | %1,1 |
| 4 – Darboğaz | 77,1 | 59,36 | 1 397,8 | 0 | 1 | %7,8 |
| 5 – Döngüsel bağımlılık | 58,6 | 79,85 | 4 402,7 | 0 | 22 | %2,7 |

Ayrıntılı analiz için rapora bakınız: `docs/REPORT.pdf`.

---

## Çıktılar ve Loglama

Program her olayı aşağıdaki biçimde yazar:

```text
[  zaman ms] [THREAD] olay
```

Loglanan olaylar:

| Olay | Örnek |
| --- | --- |
| Üretim | `[    5 ms] [P1  ] A tamponuna 1173 uretti (doluluk 1/5)` |
| Tüketim | `[    5 ms] [C1  ] A tamponundan 1173 tuketti (doluluk 0/5)` |
| Kilit alma / bırakma | `[    5 ms] [P1  ] A kilidini aldi` / `A kilidini birakti` |
| Bekleme | `[   10 ms] [P1  ] A tamponu dolu, bekliyor` |
| Beklemenin bitmesi | `[   15 ms] [P1  ] A tamponunda bekleme bitti (4.9 ms bloke kaldi)` |
| Kilitlenme | `[  301 ms] [DLK ] KILITLENME TESPIT EDILDI: C1 -> C3 -> C1 (toplam 1)` |
| Kurtarma | `[  301 ms] [DLK ] KURTARMA: kurban C3 secildi, elindeki kilidi (B) birakmasi istendi` |

Özel kaynak etiketleri:

| Etiket | Kaynak |
| --- | --- |
| `MAIN` | Ana program |
| `SYS` | Tampon oluşturma / durdurma |
| `DLK` | Kilitlenme izleyicisi |
| `MET` | Performans özeti |

Loglar hem **ekrana** hem de `outputs/son_calisma_log.txt` dosyasına yazılır. Deneylerin terminal çıktıları `outputs/deneyN_cikti.txt` dosyalarındadır.

Program sonunda yapılandırma özeti, **PERFORMANS OZETI** tablosu ve thread telemetri özeti yazdırılır.

---

## Mimari ve Modüller

![Sistem mimarisi](docs/img/sistem_mimarisi.png)

| Modül | Dosyalar | Görevi |
| --- | --- | --- |
| `main` | `src/main.c` | Yapılandırmayı yükler, modülleri ve thread'leri başlatır, süre dolunca veya sinyal gelince kontrollü kapanışı yönetir. |
| `config` | `src/config.c/.h` | Yapılandırma dosyasını ayrıştırır ve doğrular. |
| `producer` | `src/producer.c/.h` | Üretici thread'ler. Üretici numarasıyla etiketlenmiş değerler üretir (örn. P2 → `2xxx`). |
| `consumer` | `src/consumer.c/.h` | Tüketici ve aktarıcı thread'ler. `deadlock:1` modunda aktarıcıları kilitlenme senaryosuna yönlendirir. |
| `buffer` | `src/buffer.c/.h` | Sınırlı dairesel tampon; mutex ve semaforlarla senkronizasyon. |
| `deadlock` | `src/deadlock.c/.h` | Kaynak tablosu, bekleme grafiği, izleyici thread, kurtarma. |
| `deadlock_scenario` | `src/deadlock_scenario.c/.h` | Deney 3 için zıt sırada kilit alma senaryosu. |
| `metrics` | `src/metrics.c/.h` | Thread bazında sayaçlar ve performans özeti. |
| `logger` | `src/common/logger.c/.h` | Thread-safe, zaman damgalı loglama. |
| `utils` | `src/common/utils.c/.h` | Milisaniye bekleme ve zaman ölçümü yardımcıları. |

### Program akışı

1. Yapılandırma dosyası okunur ve doğrulanır.
2. Logger, metrikler ve A/B tamponları hazırlanır.
3. Kilitlenme izleyicisi başlatılır, ardından tüm üretici, tüketici ve aktarıcı thread'ler oluşturulur.
4. Ana program `t` saniye (veya bir kesme sinyali gelene kadar) bekler.
5. Çalışma ve tampon bayrakları kapatılır, bekleyen thread'ler en geç 100 ms içinde çıkar.
6. Tüm thread'ler beklenir (*join*), izleyici durdurulur, performans özeti yazdırılır ve kaynaklar serbest bırakılır.

---

## Senkronizasyon Tasarımı

Her tampon için kullanılan araçlar:

| Araç | Başlangıç değeri | Görevi |
| --- | --- | --- |
| Mutex | Açık | Ekleme/çıkarma kritik bölgesine aynı anda tek thread girer. |
| *Boş yer* semaforu (`empty`) | Tampon kapasitesi | Tampon doluysa üretici bekler. |
| *Dolu yer* semaforu (`full`) | 0 | Tampon boşsa tüketici bekler. |

**Ekleme (üretici):** *boş yer* semaforunu bekle → mutex'i al → elemanı ekle → mutex'i bırak → *dolu yer* semaforunu artır.
**Çıkarma (tüketici):** *dolu yer* semaforunu bekle → mutex'i al → elemanı çıkar → mutex'i bırak → *boş yer* semaforunu artır.

Temel tasarım kararları:

- **Önce semafor, sonra mutex.** Thread'ler beklerken hiçbir kilit tutmaz. Ters sıra kendi kendine kilitlenmeye yol açardı.
- **Zaman aşımlı bekleme.** Semafor beklemesi 100 ms'lik dilimler halinde yapılır. Böylece süre dolduğunda bekleyen thread'ler takılı kalmaz.
- **Atomik bayraklar.** Çalışma ve tampon aktiflik bayrakları atomik işlemlerle okunur ve yazılır.
- **Log mutex'i.** Aynı anda yazan thread'lerin log satırları birbirine karışmaz.

---

## Kilitlenme Tespiti ve Kurtarma

- Tampon modülü her kilit işleminde izleyiciye **bekleme başladı / kilit alındı / kilit bırakıldı** olaylarını bildirir. Bu olaylar mutex ile korunan bir **kaynak tablosunda** toplanır.
- İzleyici thread her **300 ms**'de bir tablonun kopyasını alır ve **bekleme grafiğini** kurar. Grafikte T1 → T2 kenarı, "T1'in beklediği kaynak şu an T2'de" demektir.
- Grafikte **DFS** ile döngü aranır. Döngüdeki tüm thread'ler en az 200 ms'dir bekliyorsa bu bir **kilitlenme** sayılır.
- Ek kurallar:

| Durum | Koşul |
| --- | --- |
| Bloke thread | Aynı beklemede 1 sn'den uzun kalan thread |
| Kaynak çekişmesi | Bir kaynağı en az 3 thread bekliyorsa |
| Sistem ilerlemiyor | Tüm thread'ler 2 sn'den uzun süredir bekliyorsa |

- **Kurtarma:** Döngüden beklemeye en son başlayan thread *kurban* seçilir, elindeki kilidi bırakır, rastgele bir süre bekleyip yeniden dener. 2 sn'lik zaman aşımı ek bir güvenlik ağı olarak çalışır.

**Deney 3 senaryosu** (`deadlock:1`): `A>Cx>B` aktarıcıları önce A sonra B kilidini, `B>Cx>A` aktarıcıları önce B sonra A kilidini alır. İki aktarıcı aynı anda birer kilit tuttuğunda döngüsel bekleme oluşur.

---

## Performans Metrikleri

Program sonunda yazdırılan **PERFORMANS OZETI** şunları içerir:

| Metrik | Açıklama |
| --- | --- |
| Verim (throughput) | Saniyede tüketilen öğe sayısı (aktarıcıların taşıdığı öğeler dahil) |
| Ortalama bekleme | Tüm tampon işlemlerinin bekleme süresi ortalaması |
| Ortalama / en uzun bloke süresi | Gerçekten bekleyen işlemlerin bekleme süreleri |
| Kilitlenme sayısı ve sıklığı | Tespit edilen kilitlenmeler (adet ve dakikada) |
| Bloke thread / kaynak çekişmesi / ilerlememe | İzleyicinin rapor sayıları |
| CPU kullanımı | (kullanıcı + sistem CPU süresi) / gerçek süre |
| Thread tablosu | Her thread için üretim, tüketim, bloke sayısı, toplam/ortalama/en uzun bloke süresi |

---

## Birim Testi

`tests/buffer_test.c`, sınırlı tampon modülünü diğer modüllerden bağımsız olarak test eder: 2 üretici (5 ms), 2 tüketici (10 ms), A[5] tamponu, 2 saniye. Makefile bu dosyayı derlemez. Elle derlemek için proje kökünde:

```bash
gcc -pthread -Isrc -Isrc/common tests/buffer_test.c src/buffer.c \
    src/common/logger.c src/common/utils.c src/deadlock.c src/metrics.c \
    -o buffer_test
./buffer_test | tail -2
```

Beklenen çıktı (sayılar küçük farklılık gösterebilir):

```text
Uretilen: 399, Tuketilen: 394, Tamponda kalan: 5
TEST BASARILI
```

---

## Dizin Yapısı

```text
thread-pool/
├── Makefile
├── README.md
├── configs/                  # Yapılandırma dosyaları
│   ├── ornek.txt             # PDF'teki örnek
│   └── deney1.txt … deney5.txt
├── docs/
│   ├── REPORT.pdf            # Teknik rapor
│   └── img/                  # Rapordaki şekiller
├── outputs/                  # Deney terminal çıktıları
│   ├── deney1_cikti.txt … deney5_cikti.txt
│   └── buffer_test_ciktisi.txt
├── src/
│   ├── main.c
│   ├── config.c / config.h
│   ├── producer.c / producer.h
│   ├── consumer.c / consumer.h
│   ├── buffer.c / buffer.h
│   ├── deadlock.c / deadlock.h
│   ├── deadlock_scenario.c / deadlock_scenario.h
│   ├── metrics.c / metrics.h
│   └── common/
│       ├── logger.c / logger.h
│       └── utils.c / utils.h
└── tests/
    └── buffer_test.c         # Tampon modülü birim testi
```

---

## Rapor

Projenin teknik raporu `docs/REPORT.pdf` dosyasındadır. Rapor şu bölümleri içerir:

1. Giriş
2. Tasarım yaklaşımı
3. Senkronizasyon tasarımı
4. Kilitlenme (deadlock) tespit yöntemi
5. Deneyler
6. Performans değerlendirmesi
7. Sonuç