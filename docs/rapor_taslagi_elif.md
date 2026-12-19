# İşletim Sistemleri Dönem Projesi — Rapor Taslağı (`thread-pool`)

Bu doküman, `thread-pool` deposundaki kaynak dosyalar (`src/`), yapılandırma dosyaları (`configs/`) ve beş deneyin çıktı dosyaları (`outputs/deney1_cikti.txt` – `outputs/deney5_cikti.txt`) incelenerek hazırlanmıştır. Raporun **b) Tasarım Yaklaşımı ve Sistem Mimarisi** ve **e) Deneyler** bölümlerini eksiksiz biçimde içerir.

---

## b) Tasarım Yaklaşımı ve Sistem Mimarisi

Sistem, sınırlı tampon (*bounded buffer*) problemine dayalı, yapılandırma dosyasıyla yönlendirilen ve birden çok üretici/tüketici iş parçacığını POSIX iş parçacıkları (`pthread`) ile yöneten modüler bir mimariye sahiptir. Her sorumluluk ayrı bir modülde toplanmış; senkronizasyon, günlükleme, kilitlenme tespiti ve performans ölçümü merkezi altyapı bileşenleri üzerinden koordine edilmiştir.

### Modüllerin rolleri ve birbirleriyle ilişkileri

| Modül | Kaynak Dosyalar | Rolü ve Diğer Modüllerle İlişkisi |
| --- | --- | --- |
| `main` | `src/main.c` | Programın yaşam döngüsünü yöneten ana orkestrasyon katmanıdır. Komut satırından alınan yapılandırma dosyasını (belirtilmezse `configs/ornek.txt`) `config` ile yükler; `logger`, `buffer`, `metrics` ve `deadlock` modüllerini başlatır; üretici/tüketici iş parçacıklarını oluşturur; süre dolana veya `SIGINT`/`SIGTERM` sinyali gelene kadar `50 ms` dilimlerle bekler ve güvenli kapanış ile özet raporlamayı yürütür. |
| `config` | `src/config.h`, `src/config.c` | Yapılandırma dosyasını satır satır okur, `//` yorumlarını temizler ve tampon boyutlarını (`A[...]`, `B[...]`), çalışma süresini (`t:...`), isteğe bağlı kilitlenme bayrağını (`deadlock:0` veya `deadlock:1`), yönlendirmeleri ve periyotları ayrıştırır. En fazla `64` iş parçacığı destekler; bütünsel tutarlılık kontrollerini yaparak hatalı tanımları reddeder ve doğrulanmış ayarları `main` modülüne aktarır. |
| `producer` | `src/producer.h`, `src/producer.c` | Her üretici iş parçacığının (`P1`, `P2`, ...) çalışma mantığını yürütür. `config` üzerinden aldığı hedef tampona (`A` veya `B`) ve periyot değerine göre çalışır. İş parçacığı kimliği, zaman damgası ve iş parçacığı adresinden türetilen çekirdekle 32-bit Xorshift tabanlı rastgele 3 basamaklı yük üretir ve bunu üretici numarası etiketiyle birleştirir. Veriyi `buffer` üzerinden hedef tampona bırakır, `10 ms` uyku dilimleriyle kapanışı geciktirmeden durur. |
| `consumer` | `src/consumer.h`, `src/consumer.c` | Tek yönlü tüketicileri (`A>C1`), ara aktarıcıları (`B>C3>A`) ve `deadlock:1` açıkken Deney 3 kilitlenme modunu çalıştırır. Normal modda `buffer` üzerinden giriş tamponundan veri alır, `10 ms` dilimlerle işleme süresini simüle eder ve çıkış tamponu varsa veriyi güncelleyip çıkış tamponuna iletir. `deadlock:1` modunda ve yalnızca çift tamponlu aktarıcılarda kontrolü `deadlock_scenario` modülüne devreder. |
| `buffer` | `src/buffer.h`, `src/buffer.c` | `A` ve `B` sınırlı tamponlarını dairesel dizi olarak yönetir. Karşılıklı dışlama için `mutex`, boş yer takibi için `empty` semaforu ve dolu yer takibi için `full` semaforu kullanır. Normal ekleme ve çıkarmada kilitlenmeyi önlemek için önce semafor beklenir, sonra `mutex` alınır. Semafor beklemeleri `100 ms` aralıklarla zaman aşımlı yapıldığından kapanışta bekleyen iş parçacıkları güvenle çıkabilir. |
| `logger` | `src/common/logger.h`, `src/common/logger.c` | Tüm modüllerin kullandığı iş parçacığı güvenli günlükleme (log) altyapısıdır. Çıktı satırlarının karışmasını tek bir `mutex` kilidiyle önler. Her satırı monotonik başlangıç zamanına göre geçen milisaniye ve kaynak/iş parçacığı kimliğiyle hem ekrana hem dosyaya anında yazar. |
| `deadlock` | `src/deadlock.h`, `src/deadlock.c` | `buffer` ve `deadlock_scenario` modüllerinden gelen bekleme, edinme, bırakma ve zaman aşımı kancalarını `mutex` korumalı kaynak tablosunda toplar. Ayrı bir izleyici iş parçacığı `300 ms` aralıklarla tablonun anlık kopyasını alır ve bekleme grafiği üzerinde DFS ile döngüsel beklemeyi arar. Ayrıca `1000 ms` üzeri bloke kalan iş parçacıklarını, kaynak çekişmesini ve sistem ilerlememe durumunu tespit eder. |
| `deadlock_scenario` | `src/deadlock_scenario.h`, `src/deadlock_scenario.c` | Deney 3 (`deadlock:1`) için zıt sıralı çift kilit alma ve zaman aşımlı geri çekilme senaryosunu uygular. Aktarıcı tüketici önce giriş tamponunun kilidini alır, `8 ms` tutar ve çıkış tamponunun kilidini en fazla `2000 ms` zaman aşımlı olarak ister. Zaman aşımında ilk kilidi bırakarak döngüyü kırar ve rastgele süre bekler. |
| `metrics` | `src/metrics.h`, `src/metrics.c` | Her iş parçacığının üretim, tüketim, toplam bekleme olayı, gerçek bloke olma sayısı, toplam bloke süresi ve en uzun bloke süresini `mutex` korumalı tabloda biriktirir. Program sonunda kilitlenme, ilerlememe, bloke raporu ve kaynak çekişmesi sayılarını `deadlock` modülünden çeker ve performans özetini `logger` üzerinden yazar. |

### Genel sistem mimarisi ve veri akışı

Aşağıdaki şema, yapılandırma dosyasından başlayan başlatma akışını, iş parçacıklarının iki paylaşılan tamponla ilişkisini ve gözlemleme (loglama, metrik, kilitlenme izleme) katmanlarının konumunu göstermektedir:

```text
                        +------------------------+
                        | Yapilandirma Dosyasi   |
                        |  (configs/deney*.txt)  |
                        +-----------+------------+
                                    |
                                    v
                        +------------------------+
                        |     config modulu      |
                        | (ayristirma ve dogru.) |
                        +-----------+------------+
                                    |
                                    v
+------------------+    +------------------------+    +------------------+
|  Ureticiler (P)  |--->|                        |--->| Tuketiciler (C)  |
+------------------+    |    Sinirli Tamponlar   |    +------------------+
                        |    A ve B (dairesel)   |
+------------------+    |  mutex + semaforlar    |    +------------------+
| Aktaricilar      |<-->|                        |<-->| Kilitlenme       |
| (A->B / B->A)    |    +-----------+------------+    | Izleyicisi (DLK) |
+------------------+                |                 +------------------+
                                    |
                                    v
                    +---------------+---------------+
                    |                               |
                    v                               v
        +-----------------------+       +-----------------------+
        |   logger modulu       |       |   metrics modulu      |
        | (zaman damgali kayit) |       | (performans ozeti)    |
        +-----------------------+       +-----------------------+
```

### Yapılandırma odaklı tasarım ve doğrulama kuralları

Sistemdeki tüm deneyler `configs/` dizini altında tutulan düz metin dosyalarıyla tanımlanır. Bir yapılandırma dosyası üç temel bilgi grubunu içerir: sistemin genel parametreleri (çalışma süresi `t`, kilitlenme senaryosu anahtarı `deadlock: 0/1`), tampon tanımları (`A` ve `B` tamponlarının kapasiteleri) ve iş parçacığı listesi (her thread'in benzersiz kimliği, rolü ve milisaniye cinsinden çalışma periyodu).

| Kontrol türü | Denetlenen durum | Hata durumunda davranış |
| --- | --- | --- |
| Sözdizimi ve format | Boş satırlar, yorum satırları, eksik alanlar ve tanımsız anahtar kelimeler | Anlamlı hata mesajıyla ayrıştırma durdurulur, program başlatılmaz. |
| Sayısal aralık kontrolü | Tampon kapasitelerinin, çalışma süresinin (`t`) ve thread periyotlarının sıfır veya negatif girilmesi | Geçersiz değer bildirilir ve çıkış koduyla güvenli şekilde sonlanılır. |
| Tampon adı tutarlılığı | Thread tanımlarında `A` ve `B` dışında tanımlanmamış bir tampon adı kullanılması | İlgili satır belirtilerek yapılandırma reddedilir. |
| Kimlik ve rol doğrulaması | Aynı thread kimliğinin (ör. iki kez `P1`) tanımlanması veya geçersiz bir rol verilmesi | Çakışma veya tanımsız rol raporlanarak başlatma iptal edilir. |

### Sistem yaşam döngüsü ve sıralı kapanış

1. **Hazırlık ve doğrulama:** Ana program komut satırından gelen yapılandırma dosyasını okur ve doğrular. Ardından loglama dosyası açılır, metrik yapısı sıfırlanır ve `A` ile `B` dairesel tamponları oluşturulur.
2. **İzleyici ve iş parçacıklarının başlatılması:** İlk olarak kilitlenme izleyici thread'i başlatılır; böylece sistemdeki en erken kilit alma ve bırakma olayları bile izleme kapsamına girer. Hemen ardından yapılandırmada listelenen tüm üretici, tüketici ve aktarıcı thread'ler oluşturulur.
3. **Süreli çalışma ve kapanış sinyali:** Ana program yapılandırmada belirtilen `t` süresi boyunca bekler. Süre dolduğunda önce sistemin genel çalışma bayrağı, ardından `A` ve `B` tamponlarının aktiflik bayrakları atomik olarak kapatılır. Bu aşamada henüz hiçbir kaynak serbest bırakılmaz.
4. **Senkronize sonlandırma ve temizlik:** Semaforlarda bekleyen thread'ler, 100 ms'lik zaman aşımlı bekleme dilimleri sayesinde kapanış sinyalini en geç 100 ms içinde fark eder ve döngülerinden çıkar. Ana program tüm iş parçacıklarının sonlanmasını bekledikten (*join*) sonra izleyici thread'ini durdurur, performans özet tablosunu yazdırır ve tüm kaynakları temizleyerek çıkış kodu `0` ile sonlanır.

---

## e) Deneyler

*Hazırlayan: Elif (Üye 2)*

Tasarlanan çok iş parçacıklı üretici–tüketici sisteminin farklı yük, darboğaz, kilitlenme ve döngüsel bağımlılık koşulları altında nasıl davrandığını sistematik biçimde sınamak amacıyla şartnamede tanımlanan beş deney gerçekleştirildi. Deneylerin tamamı **aynı derlenmiş ikili dosya** ve `configs/` dizini altında tutulan ayrı yapılandırma dosyalarıyla, kodda hiçbir değişiklik yapılmadan çalıştırıldı. Her deney **60 saniye** boyunca yürütüldü ve ham log çıktıları `outputs/deney1_cikti.txt` – `outputs/deney5_cikti.txt` dosyalarına kaydedildi.

### Deney düzeneği ve yapılandırma matrisi

| Deney | Senaryo | Tamponlar | Üreticiler | Tüketiciler / Aktarıcılar | Süre | Temel hedef |
| --- | --- | --- | --- | --- | --- | --- |
| **Deney 1** | Düşük yük | `A[6]` | `P1`, `P2` (10 ms) | `C1`, `C2` (10 ms) | 60 sn | Temel üretici–tüketici doğruluğunu, veri kaybı olmadığını ve ölçüm tutarlılığını göstermek |
| **Deney 2** | Yüksek yük | `A[20]` | `P1`–`P10` (10 ms) | `C1`–`C10` (10 ms) | 60 sn | Thread ve tampon sayısı 5 katına çıktığında ölçeklenebilirliği ve kilit çekişmesini ölçmek |
| **Deney 3** | Zıt sırada kilit | `A[5]`, `B[5]` | 4 üretici | 4 aktarıcı (`A↔B`), 1 tüketici (`deadlock:1`) | 60 sn | Bilinçli kilitlenme oluşturarak bekleme grafiği tespitini ve kurban seçimiyle kurtarmayı doğrulamak |
| **Deney 4** | Darboğaz | `A[5]` | `P1`–`P4` (50 ms) | `C1`–`C10` (10 ms) | 60 sn | Üretici yavaş, tüketici hızlıyken bekleme sürelerini ve tüketiciler arası adaletsizliği incelemek |
| **Deney 5** | Döngüsel bağımlılık | `A[5]`, `B[5]` | `P1`, `P2` (100 ms) | 2 aktarıcı (`A→B`), 6 aktarıcı (`B→A`), `C9`–`C10` | 60 sn | `A → B → A` döngüsünde kaynak çekişmesi, sanal tüketim artışı ve ilerlememe koşullarını gözlemlemek |

### Genel sonuç tablosu

| Deney | Verim (öğe/sn) | Ort. bekleme (ms) | En uzun bloke (ms) | Kilitlenme (adet / dk) | Kaynak çekişmesi | CPU |
| --- | --- | --- | --- | --- | --- | --- |
| **1 – Düşük yük** | 195,6 | 0,02 | 1,6 | 0 / 0 | 1 | %3,1 |
| **2 – Yüksek yük** | 981,9 | 0,01 | 4,2 | 0 / 0 | 4 | %10,0 |
| **3 – Zıt sırada kilit** | 4,5 | 407,90 | 7 246,0 | 199 / 198,0 | 2 | %1,1 |
| **4 – Darboğaz** | 77,1 | 59,36 | 1 397,8 | 0 / 0 | 1 | %7,8 |
| **5 – Döngüsel bağımlılık** | 58,6 | 79,85 | 4 402,7 | 0 / 0 | 22 | %2,7 |

### Deney 1 – Düşük yük: temel doğrulama ve tutarlılık

Deney 1, sistemin en sade ve dengeli çalışma koşulunu oluşturmak üzere tasarlandı. İki üretici (`P1`, `P2`) ve iki tüketici (`C1`, `C2`), 6 elemanlık tek bir tampon (`A[6]`) üzerinde eşit periyotla (10 ms) çalıştırıldı. Her üretici 10 ms'de bir öğe üretebildiği için toplam teorik üst sınır **200 öğe/sn**'dir. 60 saniyelik çalışma sonunda sistem **195,6 öğe/sn** verime ulaşarak teorik sınırın **%97,8**'ini gerçekleştirdi. Üretilen ve tüketilen toplam öğe sayısı birebir eşit çıktı (**11 740 üretim, 11 740 tüketim**). Ortalama bekleme yalnızca **0,02 ms**, en uzun bloke süresi **1,6 ms** oldu; yalnızca 1 kez anlık kaynak çekişmesi raporlandı ve CPU kullanımı **%3,1** düzeyinde kaldı.

### Deney 2 – Yüksek yük: ölçeklenebilirlik ve eşzamanlılık maliyeti

Deney 2'de üretici ve tüketici sayısı 5 katına (`P1`–`P10` ve `C1`–`C10`), tampon kapasitesi ise `A[20]` düzeyine çıkarıldı (teorik üst sınır **1 000 öğe/sn**). Çalışma sonucunda **981,9 öğe/sn** verim elde edildi; bu değer Deney 1'e kıyasla tam **5,0 kat** artış anlamına gelmektedir ve neredeyse ideal doğrusal ölçeklenmeyi gösterir. Ortalama bekleme **0,01 ms** seviyesinde kalırken, yoğun eşzamanlılık nedeniyle kaynak çekişmesi raporu 1'den **4**'e, en uzun bloke süresi ise 1,6 ms'den **4,2 ms**'ye yükseldi. CPU kullanımı **%10,0** ile beş deney arasındaki en yüksek seviyeye ulaştı. Kapanışta **58 959** öğe üretildi, **58 955** öğe tüketildi; aradaki 4 öğe tamponda bekleyen geçerli verilerdir.

### Deney 3 – Zıt sırada kilit: kilitlenme oluşturma, tespit ve kurtarma

Yapılandırma dosyasında `deadlock: 1` anahtarı etkinleştirildi; `C1`–`C2` önce `A` sonra `B`, `C3`–`C4` ise önce `B` sonra `A` kilidini alıp ilk kilidi 8 ms bekletti. 60 saniye boyunca kilitlenme izleyicisi toplam **199 kilitlenme** (dakikada **198,0**) tespit etti ve tamamını kurban seçimi ve geri çekilme ile çözdü. Sistem tamamen kilitlenmeden çalışmayı sürdürdü; ancak tespit/kurtarma döngülerinin maliyeti nedeniyle verim **4,5 öğe/sn**'ye düştü, ortalama bekleme **407,90 ms**'ye ve en uzun bloke süresi **7 246,0 ms**'ye yükseldi. CPU kullanımı **%1,1** ile en düşük değerde kaldı.

### Deney 4 – Darboğaz: yeniden üretim ve tüketiciler arası adaletsizlik

İlk rapor taslağında `outputs/deney4_cikti.txt` dosyası yalnızca 30 satırlık özeti içerdiği için diğer deneylerle tam uyumluluk sağlamak amacıyla Deney 4 yeniden çalıştırıldı; üretilen **36 849 satırlık** tam log çıktısı depoya eklendi ve rapor bu yeni ölçümlerle güncellendi. Dört yavaş üretici (`P1`–`P4`, 50 ms → teorik sınır **80 öğe/sn**) ile 10 hızlı tüketici (`C1`–`C10`, 10 ms → toplam kapasite **1 000 öğe/sn**) `A[5]` tamponunda çalıştırıldı. **60,1 saniye** sonunda **4 636** öğe üretildi ve **4 636** öğe tüketildi; verim **77,1 öğe/sn** olarak ölçüldü.

| Thread grubu | Üretim / Tüketim | Bloke sayısı | Ortalama bloke (ms) | En uzun bloke (ms) | Gözlemlenen davranış |
| --- | --- | --- | --- | --- | --- |
| Üreticiler (`P1`–`P4`) | Her biri 1 159 üretim | 0 | 0,00 | 0,0 | Tampon hiç dolmadığı için üreticiler hiç beklemedi. |
| Hızlı tüketiciler (`C1`–`C3`, `C5`) | 579–582 tüketim | 558–564 | 95,50–96,57 | 189,9–291,5 | Görece düzenli pay alarak en az bekleyen grup oldular. |
| Orta tüketiciler (`C4`, `C6`–`C8`) | 375–446 tüketim | 359–439 | 125,80–156,09 | 487,0–489,7 | Boş tamponda daha sık beklediler. |
| En çok bekleyenler (`C9`, `C10`) | 333 ve 389 tüketim | 319 ve 374 | 177,08 ve 149,46 | 1 397,7 ve 1 397,8 | Uyandırma adaletsizliği nedeniyle en fazla açlık (*starvation*) yaşayan thread'ler oldular. |

Deney genelinde 10 tüketici toplam **4 487** işlemde bloke oldu; bloke ortalaması **122,80 ms**, tüm 9 282 tampon işleminin genel ortalama beklemesi **59,36 ms** oldu. İzleyici **2 bloke thread** ve **1 kaynak çekişmesi** raporu üretti; kilitlenme sayısı `0`, CPU kullanımı **%7,8** olarak kaydedildi.

### Deney 5 – Döngüsel bağımlılık: kaynak çekişmesi ve ilerlememe analizi

İki yavaş üretici (`P1`, `P2`, 100 ms → saniyede 20 öğe) `A[5]` tamponuna veri eklerken, 2 aktarıcı `A → B` yönünde ve 6 aktarıcı `B → A` yönünde `B[5]` tamponuyla döngüsel aktarım yaptı. `C9` ve `C10` tüketicileri `A` tamponundan öğeleri çekerek döngüden çıkardı. `B` tamponunu yalnızca 2 aktarıcı doldururken 6 aktarıcı aynı anda `B`'den okuduğu için **22 kez kaynak çekişmesi** raporlandı ve beş deney arasındaki en yüksek değere ulaşıldı. Ortalama bekleme **79,85 ms**, en uzun bloke süresi **4 402,7 ms**, CPU kullanımı **%2,7** olarak ölçüldü. Öğeler döngü içinde birden fazla kez taşındığı için ölçülen verim **58,6 öğe/sn** çıktı. `C9` ve `C10` tüketicileri `A` tamponunu sürekli boşalttığı için gerçek kilitlenme ve sistem ilerlememe uyarısı `0` olarak kaldı.

## e) Deneyler

*Hazırlayan: Elif (Üye 2)*

Tasarlanan çok iş parçacıklı üretici–tüketici sisteminin farklı yük, darboğaz, kilitlenme ve döngüsel bağımlılık koşulları altında nasıl davrandığını sistematik biçimde sınamak amacıyla şartnamede tanımlanan beş deney gerçekleştirildi. Deneylerin tamamı **aynı derlenmiş ikili dosya** ve `configs/` dizini altında tutulan ayrı yapılandırma dosyalarıyla, kodda hiçbir değişiklik yapılmadan çalıştırıldı. Her deney **60 saniye** boyunca yürütüldü ve ham log çıktıları `outputs/deney1_cikti.txt` – `outputs/deney5_cikti.txt` dosyalarına kaydedildi.

### Deney düzeneği ve yapılandırma matrisi

| Deney | Senaryo | Tamponlar | Üreticiler | Tüketiciler / Aktarıcılar | Süre | Temel hedef |
| --- | --- | --- | --- | --- | --- | --- |
| **Deney 1** | Düşük yük | `A[6]` | `P1`, `P2` (10 ms) | `C1`, `C2` (10 ms) | 60 sn | Temel üretici–tüketici doğruluğunu, veri kaybı olmadığını ve ölçüm tutarlılığını göstermek |
| **Deney 2** | Yüksek yük | `A[20]` | `P1`–`P10` (10 ms) | `C1`–`C10` (10 ms) | 60 sn | Thread ve tampon sayısı 5 katına çıktığında ölçeklenebilirliği ve kilit çekişmesini ölçmek |
| **Deney 3** | Zıt sırada kilit | `A[5]`, `B[5]` | 4 üretici | 4 aktarıcı (`A↔B`), 1 tüketici (`deadlock:1`) | 60 sn | Bilinçli kilitlenme oluşturarak bekleme grafiği tespitini ve kurban seçimiyle kurtarmayı doğrulamak |
| **Deney 4** | Darboğaz | `A[5]` | `P1`–`P4` (50 ms) | `C1`–`C10` (10 ms) | 60 sn | Üretici yavaş, tüketici hızlıyken bekleme sürelerini ve tüketiciler arası adaletsizliği incelemek |
| **Deney 5** | Döngüsel bağımlılık | `A[5]`, `B[5]` | `P1`, `P2` (100 ms) | 2 aktarıcı (`A→B`), 6 aktarıcı (`B→A`), `C9`–`C10` | 60 sn | `A → B → A` döngüsünde kaynak çekişmesi, sanal tüketim artışı ve ilerlememe koşullarını gözlemlemek |

### Genel sonuç tablosu

| Deney | Verim (öğe/sn) | Ort. bekleme (ms) | En uzun bloke (ms) | Kilitlenme (adet / dk) | Kaynak çekişmesi | CPU |
| --- | --- | --- | --- | --- | --- | --- |
| **1 – Düşük yük** | 195,6 | 0,02 | 1,6 | 0 / 0 | 1 | %3,1 |
| **2 – Yüksek yük** | 981,9 | 0,01 | 4,2 | 0 / 0 | 4 | %10,0 |
| **3 – Zıt sırada kilit** | 4,5 | 407,90 | 7 246,0 | 199 / 198,0 | 2 | %1,1 |
| **4 – Darboğaz** | 77,1 | 59,36 | 1 397,8 | 0 / 0 | 1 | %7,8 |
| **5 – Döngüsel bağımlılık** | 58,6 | 79,85 | 4 402,7 | 0 / 0 | 22 | %2,7 |

### Deney 1 – Düşük yük: temel doğrulama ve tutarlılık

Deney 1, sistemin en sade ve dengeli çalışma koşulunu oluşturmak üzere tasarlandı. İki üretici (`P1`, `P2`) ve iki tüketici (`C1`, `C2`), 6 elemanlık tek bir tampon (`A[6]`) üzerinde eşit periyotla (10 ms) çalıştırıldı. Her üretici 10 ms'de bir öğe üretebildiği için toplam teorik üst sınır **200 öğe/sn**'dir. 60 saniyelik çalışma sonunda sistem **195,6 öğe/sn** verime ulaşarak teorik sınırın **%97,8**'ini gerçekleştirdi. Üretilen ve tüketilen toplam öğe sayısı birebir eşit çıktı (**11 740 üretim, 11 740 tüketim**). Ortalama bekleme yalnızca **0,02 ms**, en uzun bloke süresi **1,6 ms** oldu; yalnızca 1 kez anlık kaynak çekişmesi raporlandı ve CPU kullanımı **%3,1** düzeyinde kaldı.

### Deney 2 – Yüksek yük: ölçeklenebilirlik ve eşzamanlılık maliyeti

Deney 2'de üretici ve tüketici sayısı 5 katına (`P1`–`P10` ve `C1`–`C10`), tampon kapasitesi ise `A[20]` düzeyine çıkarıldı (teorik üst sınır **1 000 öğe/sn**). Çalışma sonucunda **981,9 öğe/sn** verim elde edildi; bu değer Deney 1'e kıyasla tam **5,0 kat** artış anlamına gelmektedir ve neredeyse ideal doğrusal ölçeklenmeyi gösterir. Ortalama bekleme **0,01 ms** seviyesinde kalırken, yoğun eşzamanlılık nedeniyle kaynak çekişmesi raporu 1'den **4**'e, en uzun bloke süresi ise 1,6 ms'den **4,2 ms**'ye yükseldi. CPU kullanımı **%10,0** ile beş deney arasındaki en yüksek seviyeye ulaştı. Kapanışta **58 959** öğe üretildi, **58 955** öğe tüketildi; aradaki 4 öğe tamponda bekleyen geçerli verilerdir.

### Deney 3 – Zıt sırada kilit: kilitlenme oluşturma, tespit ve kurtarma

Yapılandırma dosyasında `deadlock: 1` anahtarı etkinleştirildi; `C1`–`C2` önce `A` sonra `B`, `C3`–`C4` ise önce `B` sonra `A` kilidini alıp ilk kilidi 8 ms bekletti. 60 saniye boyunca kilitlenme izleyicisi toplam **199 kilitlenme** (dakikada **198,0**) tespit etti ve tamamını kurban seçimi ve geri çekilme ile çözdü. Sistem tamamen kilitlenmeden çalışmayı sürdürebildi; ancak tespit/kurtarma döngülerinin maliyeti nedeniyle verim **4,5 öğe/sn**'ye düştü, ortalama bekleme **407,90 ms**'ye ve en uzun bloke süresi **7 246,0 ms**'ye yükseldi. CPU kullanımı **%1,1** ile en düşük değerde kaldı.

### Deney 4 – Darboğaz: yeniden üretim ve tüketiciler arası adaletsizlik

İlk rapor taslağında `outputs/deney4_cikti.txt` dosyası yalnızca 30 satırlık özeti içerdiği için diğer deneylerle tam uyumluluk sağlamak amacıyla Deney 4 yeniden çalıştırıldı; üretilen **36 849 satırlık** tam log çıktısı depoya eklendi ve rapor bu yeni ölçümlerle güncellendi. Dört yavaş üretici (`P1`–`P4`, 50 ms → teorik sınır **80 öğe/sn**) ile 10 hızlı tüketici (`C1`–`C10`, 10 ms → toplam kapasite **1 000 öğe/sn**) `A[5]` tamponunda çalıştırıldı. **60,1 saniye** sonunda **4 636** öğe üretildi ve **4 636** öğe tüketildi; verim **77,1 öğe/sn** olarak ölçüldü.

| Thread grubu | Üretim / Tüketim | Bloke sayısı | Ortalama bloke (ms) | En uzun bloke (ms) | Gözlemlenen davranış |
| --- | --- | --- | --- | --- | --- |
| Üreticiler (`P1`–`P4`) | Her biri 1 159 üretim | 0 | 0,00 | 0,0 | Tampon hiç dolmadığı için üreticiler hiç beklemedi. |
| Hızlı tüketiciler (`C1`–`C3`, `C5`) | 579–582 tüketim | 558–564 | 95,50–96,57 | 189,9–291,5 | Görece düzenli pay alarak en az bekleyen grup oldular. |
| Orta tüketiciler (`C4`, `C6`–`C8`) | 375–446 tüketim | 359–439 | 125,80–156,09 | 487,0–489,7 | Boş tamponda daha sık beklediler. |
| En çok bekleyenler (`C9`, `C10`) | 333 ve 389 tüketim | 319 ve 374 | 177,08 ve 149,46 | 1 397,7 ve 1 397,8 | Uyandırma adaletsizliği nedeniyle en fazla açlık (*starvation*) yaşayan thread'ler old