# Thread Pool – İşletim Sistemleri Dönem Projesi Raporu

**Grup:** Rüveyda (Üye 1), Elif (Üye 2), Rümeysa (Üye 3)
**Repo:** https://github.com/thread-pool-OS/thread-pool

> Bu dosya grubun ortak raporudur. Her üye kendi bölümünü ilgili başlığın altına ekler.
> Raporda kod bulunmaz; yalnızca açıklama, şema, tablo ve grafik yer alır.

---

## a) Giriş

*Hazırlayan: Rüveyda Arslan (Üye 1)*

Görev kuyrukları, veri hatları (data pipeline), iş sıralayıcılar ve paylaşılan kaynak yöneticileri gibi pek çok gerçek sistem, aynı anda çalışan birden fazla iş parçacığının (thread) ortak bir veri alanı üzerinden haberleşmesine dayanır. Bu yapıların ortak modeli **üretici–tüketici problemidir**: üreticiler veri üretip sınırlı boyuttaki bir tampona koyar, tüketiciler de bu tampondan veri alıp işler.

Tamponun sınırlı olması ve birden fazla thread'in ona aynı anda erişmesi üç temel sorunu beraberinde getirir:

- **Tampon doluyken** üretici, yer açılana kadar beklemelidir.
- **Tampon boşken** tüketici, veri gelene kadar beklemelidir.
- **Aynı anda erişimde** iki thread aynı yuvaya yazabilir ya da eleman sayacını yanlış güncelleyebilir (yarış durumu, *race condition*). Sonuç veri kaybı, bozuk veri ya da tutarsız sayaçtır.

Bu sorunlar yanlış çözüldüğünde ikinci bir tehlike ortaya çıkar: thread'lerin birbirinin tuttuğu kaynağı sonsuza kadar beklediği **kilitlenme (deadlock)**.

### Projenin amacı

Bu projede C dili ve POSIX thread kütüphanesi (pthread) kullanılarak çok iş parçacıklı bir üretici–tüketici sistemi tasarlandı ve gerçekleştirildi. Sistemin temel özellikleri şunlardır:

- Thread'lerin sayısı, türü, çalışma periyotları ve tampon boyutları bir **yapılandırma dosyasından** okunur. Böylece kod değiştirilmeden farklı senaryolar çalıştırılabilir.
- İki paylaşılan sınırlı tampon (A ve B) vardır. Üreticiler, tüketiciler ve bir tampondan alıp diğerine aktaran **aktarıcı** thread'ler bu tamponlar üzerinde eşzamanlı çalışır.
- Karşılıklı dışlama ve bekleme **mutex ve semaforlarla** sağlanır.
- Ayrı bir izleyici thread, **bekleme grafiği (wait-for graph)** üzerinden kilitlenmeleri tespit eder ve çözer.
- Üretim, tüketim, kilit alma/bırakma ve kilitlenme olayları zaman damgalı olarak **loglanır**; verim, bekleme süreleri, bloke olma süreleri, kilitlenme sıklığı ve CPU kullanımı **ölçülür**.
- Sistem, şartnamede tanımlanan beş deney altında 60'ar saniye çalıştırılarak analiz edildi.

### Sistemin bileşenleri ve görev dağılımı

| Bileşen | Görevi | Hazırlayan |
| --- | --- | --- |
| Sınırlı tampon ve senkronizasyon | Dairesel tampon; ekleme, çıkarma, dolu/boş kontrolü; mutex ve semaforlar | Rüveyda (Üye 1) |
| Loglama modülü | Thread-safe, zaman damgalı olay kaydı | Rüveyda (Üye 1) |
| Derleme altyapısı | Makefile, depo ve dizin yapısı | Rüveyda (Üye 1) |
| Yapılandırma ayrıştırıcısı | Yapılandırma dosyasını okuma ve doğrulama | Elif (Üye 2) |
| Üretici, tüketici, aktarıcı thread'ler ve ana program | Thread'lerin oluşturulması, çalıştırılması ve kapatılması | Elif (Üye 2) |
| Kilitlenme izleyicisi ve senaryosu | Bekleme grafiği, döngü tespiti, kurtarma; Deney 3 senaryosu | Rümeysa (Üye 3) |
| Performans metrikleri | Verim, bekleme, bloke süresi, CPU ölçümü ve özet tablo | Rümeysa (Üye 3) |

Raporun devamında önce sistemin genel tasarımı (b), ardından thread'lerin nasıl senkronize edildiği (c) ve kilitlenmelerin nasıl tespit edildiği (d) anlatılmaktadır. Daha sonra deneyler (e) ve performans sonuçları (f) sunulmakta, son bölümde (g) elde edilen sonuçlar değerlendirilmektedir.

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

## c) Senkronizasyon tasarımı

*Hazırlayan: Rüveyda Arslan (Üye 1)*

### Korunması gereken ortak durum

Her sınırlı tampon; elemanların tutulduğu bir dizi, bir sonraki okunacak yuvayı gösteren **baş** göstergesi, bir sonraki yazılacak yuvayı gösteren **son** göstergesi ve tampondaki **eleman sayısından** oluşur. Tampon dairesel (circular) çalışır: göstergeler dizinin sonuna gelince başa döner.

Bu dört değer birlikte tutarlı olmalıdır. Örneğin iki üretici aynı anda ekleme yaparsa ikisi de aynı "son" yuvasını okuyup aynı yere yazabilir. Bu durumda bir eleman kaybolur, sayaç ise iki kez artarak gerçekte olmayan bir elemanı gösterir. Bu nedenle tampon üzerindeki her ekleme ve çıkarma işlemi bir **kritik bölge** olarak ele alınmıştır.

### Kullanılan senkronizasyon araçları

| Araç | Adet | Başlangıç değeri | Görevi |
| --- | --- | --- | --- |
| Mutex | Her tampon için 1 | Açık | Ekleme ve çıkarma kritik bölgesine aynı anda yalnızca bir thread'in girmesini sağlar (karşılıklı dışlama). |
| *Boş yer* semaforu | Her tampon için 1 | Tampon kapasitesi | Tampondaki boş yuva sayısını tutar. Boş yer yoksa üretici burada bekler. |
| *Dolu yer* semaforu | Her tampon için 1 | 0 | Tampondaki dolu yuva sayısını tutar. Veri yoksa tüketici burada bekler. |
| Log mutex'i | 1 | Açık | Aynı anda log yazan thread'lerin satırlarının birbirine karışmasını önler. |
| Atomik çalışma bayrakları | Sistem ve her tampon için | Çalışıyor | Çalışma süresi dolduğunda tüm thread'lere "dur" bilgisini güvenli şekilde iletir. |

Mutex, "aynı anda tek thread" kuralını uygular. Semaforlar ise "ne zaman beklenmeli" sorusunu yanıtlar. İkisi birlikte kullanıldığında hem tutarlılık hem de doğru bekleme sağlanır. Kilitlenme izleyicisinin kaynak tablosu ve metrik sayaçları da aynı ilkeyle kendi mutex'leri ya da atomik işlemlerle korunur (ayrıntılar d ve f bölümlerinde).

### Ekleme ve çıkarma akışı

| Adım | Üretici (ekleme) | Tüketici (çıkarma) |
| --- | --- | --- |
| 1 | *Boş yer* semaforunu azaltır. Tampon doluysa burada bekler. | *Dolu yer* semaforunu azaltır. Tampon boşsa burada bekler. |
| 2 | Tamponun mutex'ini alır. *(kritik bölge başlar)* | Tamponun mutex'ini alır. *(kritik bölge başlar)* |
| 3 | Elemanı "son" yuvasına yazar, göstergeyi dairesel olarak ilerletir, sayacı bir artırır. | Elemanı "baş" yuvasından okur, göstergeyi dairesel olarak ilerletir, sayacı bir azaltır. Eleman tampondan silinmiş olur. |
| 4 | Mutex'i bırakır. *(kritik bölge biter)* | Mutex'i bırakır. *(kritik bölge biter)* |
| 5 | *Dolu yer* semaforunu artırarak bekleyen bir tüketiciyi uyandırır. | *Boş yer* semaforunu artırarak bekleyen bir üreticiyi uyandırır. |

Aktarıcı thread'ler (örneğin B'den alıp A'ya yazan) bu iki akışı art arda uygular: önce giriş tamponundan çıkarma, ardından hesaplama süresi kadar bekleme, sonra çıkış tamponuna ekleme. İki işlem arasında hiçbir kilit tutulmaz. Böylece normal çalışmada bir thread aynı anda en fazla bir kilide sahip olur.

### Sıralama kuralı: önce semafor, sonra mutex

Tasarımın en kritik kararı, semafor beklemesinin **mutex alınmadan önce** yapılmasıdır. Sıra tersine çevrilirse, yani bir üretici önce mutex'i alıp ardından tampon dolu olduğu için semaforda beklerse, mutex'i elinde tutarak uyumuş olur. Tampona yer açabilecek tek thread olan tüketici de aynı mutex'i alamadığı için sonsuza kadar bekler. Böylece sistem kendi kendine kilitlenir. Bizim tasarımımızda bir thread, bekleyebileceği tek nokta olan semaforda hiçbir kilit tutmaz. Mutex ise yalnızca birkaç işlemlik kısa kritik bölge boyunca tutulur.

Deney 3'te ise kilitlenme bilerek oluşturulmuştur: aktarıcılar bir tamponun kilidini elinde tutarken diğer tamponun kilidini bekler ve iki aktarıcı grubu A ile B kilitlerini zıt sırada alır. Bunun için tamponun kilit alma ve bırakma işlemleri, loglama ve kilitlenme izleyicisine bildirim dahil, ayrı birer işlem olarak dışarıya açılmıştır (ayrıntılar d bölümünde).

### Bekleme süresinin ölçülmesi

Bir thread semaforu önce beklemeden almayı dener. Başarılı olursa bekleme süresi sıfır kabul edilir. Başarısız olursa thread "bloke" duruma geçer: bu durum loglanır, kilitlenme izleyicisine bildirilir ve beklemenin başladığı an kaydedilir. Semafor alındığında geçen süre hesaplanarak metrik modülüne iletilir. Performans bölümündeki ortalama bekleme ve thread bloke olma süreleri bu ölçümlerden gelir.

### Programın güvenli şekilde kapanması

Sabit süreli bir sistemde önemli bir sorun, süre dolduğunda semaforda bekleyen thread'lerin hiç uyanmamasıdır. Örneğin boş tamponda bekleyen bir tüketiciye artık hiç veri gelmeyecektir. Bu nedenle semafor beklemesi tek seferlik sonsuz bir bekleme olarak değil, **100 ms'lik zaman aşımlı dilimler** halinde yapılır. Her dilimin sonunda tamponun hâlâ aktif olup olmadığına bakılır.

Çalışma süresi (yapılandırmadaki *t* değeri) dolduğunda ana program önce sistem çalışma bayrağını, ardından her tamponun aktiflik bayrağını kapatır. Bekleyen thread'ler en geç 100 ms içinde bunu fark eder, "program kapanıyor" sonucuyla döngülerinden çıkar ve ana program hepsini bekleyerek kaynakları serbest bırakır. Bayraklar atomik işlemlerle okunup yazıldığı için bu bilgi tüm thread'lere tutarlı şekilde ulaşır. Kapanış sırasında yarıda kalan beklemelerin süresi de metriklere eklenir. Böylece uzun süre bloke kalan thread'lerin bekleme süreleri kaybolmaz.

### Loglama ve izlenebilirlik

Loglama modülü de küçük bir kritik bölge örneğidir: tüm thread'ler aynı ekrana ve aynı dosyaya yazar. Bu nedenle her log satırı tek bir mutex altında, zaman damgası ve thread kimliğiyle birlikte bütün halinde yazılır, ardından çıktı hemen diske aktarılır. Program beklenmedik şekilde takılsa bile son olaylar kaybolmaz.

Şartnamede istenen tüm olaylar loglanır: üretim ve tüketim (değer ve tampon doluluğuyla birlikte), kilit alma ve bırakma, beklemeye girme ve beklemeden çıkma (bloke süresiyle birlikte) ile kilitlenmeler. Bu sayede bir thread'in tamponu ne zaman kilitlediği, ne kadar beklediği ve kimin onu uyandırdığı log üzerinden adım adım izlenebilir.

### Senkronizasyon doğruluğunun gösterilmesi

Doğruluk iki düzeyde kontrol edildi:

1. **Birim testi.** Sınırlı tampon, diğer modüllerden bağımsız olarak 2 üretici (5 ms), 2 tüketici (10 ms) ve 5 elemanlık bir tamponla 2 saniye çalıştırıldı. Üreticiler tüketicilerden iki kat hızlı olduğu için tampon sürekli doldu ve üreticiler beklemek zorunda kaldı. Sonuçta 399 eleman üretildi, 394 eleman tüketildi ve tamponda 5 eleman kaldı (399 = 394 + 5). Hiçbir eleman kaybolmadı ya da iki kez sayılmadı. Logda her "kilidi aldı" satırını aynı thread'in "kilidi bıraktı" satırının izlediği, araya başka bir thread'in girmediği görüldü. Dolu tamponda bekleyen üreticilerin, bir tüketim gerçekleştikten yaklaşık 5 ms sonra uyandığı da görüldü.
2. **Deney logları.** Beş deneyin çıktılarında toplam yaklaşık 149 000 ekleme ve çıkarma kaydı incelendi. Hiçbir kayıtta tampon doluluğu sıfırın altına düşmedi ya da tampon kapasitesini aşmadı. Deney 1'de üretilen ve tüketilen eleman sayısı birebir eşit çıktı (11 740). Deney 2'de 58 959 eleman üretildi, 58 955'i tüketildi ve aradaki 4 eleman program sonunda tamponda kaldı.

Geliştirme sırasında logların değeri somut olarak da görüldü. Bir ara sürümde tüketicinin yanlışlıkla "dolu yer" yerine "boş yer" semaforunu beklediği bir hata oluştu. Bu hata, logda tampon doluluğunun eksi değere düşmesi ve tüketicilerin "tampon dolu, bekliyor" mesajı vermesiyle hemen fark edildi ve düzeltildi. Yalnızca üretilen ve tüketilen toplamlara bakan bir test bu hatayı yakalayamamıştı. Bu deneyim, senkronizasyon doğruluğunun yalnızca sonuç sayılarıyla değil, ara durumların da izlenmesiyle gösterilmesi gerektiğini ortaya koydu.

---

## d) Kilitlenme tespit yöntemi

*Hazırlayan: Rümeysa (Üye 3)*

Kilitlenmeler, programın içinde ayrı çalışan bir izleyici thread'i tarafından tespit edilir: izleyici her 300 ms'de bir bekleme grafiği kurar ve bu grafikte döngü arar. Bulunan her kilitlenme, döngüdeki tek bir thread'in geri çekilmesiyle çözülür. Deney 3'te 60 saniyede 199 kilitlenme yakalandı ve 199'u da çözüldü.

### Kaynak tablosu

Tampon modülü her kilit işleminde kilitlenme modülüne üç olay bildirir: bekleme başladı, kilit alındı, kilit bırakıldı. Bu olaylar tek bir mutex ile korunan ortak bir tabloyu günceller.

| Kayıt | Tutulan bilgi | Güncelleyen olay |
| --- | --- | --- |
| Thread | Kimlik (P1, C3 gibi) | İlk olayda tabloya eklenir |
| Thread | Tuttuğu kaynaklar (A, B) | Kilit alındı / kilit bırakıldı |
| Thread | Beklediği kaynak ve beklemeye başlama anı | Bekleme başladı; kilit alınınca ya da zaman aşımında silinir |
| Kaynak (A, B) | Şu anki sahibi | Kilit alındı / kilit bırakıldı |
| Kaynak (A, B) | Bekleyen thread sayısı | İzleyici her kontrolde tablodan sayar |

Tablo kilidi yalnızca bu birkaç alanı güncellerken tutulur. Kilit tutulurken başka bir kilit alınmaz ve log yazılmaz. Bu yüzden tablonun kendisi yeni bir kilitlenmeye yol açamaz.

### Bekleme grafiği ve döngü arama

Bekleme grafiğinde (wait-for graph) düğümler thread'lerdir. T1 → T2 kenarı, T1'in beklediği kaynağın şu anda T2'de olduğunu gösterir. Grafikte döngü varsa döngüdeki her thread bir sonrakini bekler ve hiçbiri ilerleyemez: bu döngüsel beklemedir.

Döngü, derinlik öncelikli arama (DFS) ile bulunur. Her düğüm üç durumdan birindedir: ziyaret edilmedi, şu an arama yolunun üzerinde, bitti. Arama, yolun üzerindeki bir düğüme tekrar ulaşırsa bir geri kenar bulunmuştur. O düğümden geri kenara kadar olan yol döngünün kendisidir. Bu sistemde bir thread aynı anda en fazla bir kaynak beklediği için her düğümden en fazla bir kenar çıkar.

İzleyici her 300 ms'de bir şu adımları uygular:

1. Tablonun bir kopyasını alır. Tablo kilidi sadece kopyalama süresince tutulur.
2. Kopyadan bekleme grafiğini kurar ve DFS ile döngü arar.
3. Döngüdeki her thread en az 200 ms'dir bekliyorsa bunu kilitlenme olarak kaydeder. Daha kısa beklemeler, kilidin el değiştirdiği andaki geçici kenarlardır ve sayılmaz.
4. Aynı kilitlenmeyi bir kez sayar. Bir döngü, içindeki thread'ler ve bekleme başlangıç zamanlarıyla tanımlanır. Sonraki kontrolde aynı döngü yine görünse de sayaç artmaz.
5. Bloke thread, kaynak çekişmesi ve ilerlememe kurallarını uygular ve sonuçları loglar.

Analiz ve log yazma, tablo kilidi bırakıldıktan sonra kopya üzerinde yapılır. Bu sayede izleyici, izlediği thread'leri hiçbir zaman bekletmez.

### Bloke thread, kaynak çekişmesi ve ilerlememe

Döngü aramanın yanında izleyici her kontrolde üç kural daha uygular. Her rapor bir kez yazılır; durum bitince ya da yeni bir bekleme başlayınca tekrar raporlanabilir.

| Tespit | Koşul | Deney loglarından örnek |
| --- | --- | --- |
| Bloke thread | Bir thread aynı beklemede 1 sn'den uzun kalırsa | `BLOKE THREAD: P4, B kaynagini 1186 ms'dir bekliyor (kilit sahibi C3)` (Deney 3) |
| Kaynak çekişmesi | Bir kaynağı en az 3 thread bekliyorsa; sayı 3'ün altına inince "azaldı" diye kapanır | `KAYNAK CEKISMESI: B -> sahibi yok, bekleyen 6 thread: C3 C4 C5 C6 C7 C8` (Deney 5) |
| Sistem ilerlemiyor | Kayıtlı tüm thread'ler 2 sn'den uzun süredir bekliyorsa | Bu deneylerde tetiklenmedi (açıklama aşağıda) |

Son kural, semaforlarda oluşan döngüsel bağımlılık için gereklidir. Tampon dolu ya da boş olduğu için bekleyen bir thread'in beklediği şeyin bir "sahibi" yoktur. Bu yüzden bekleme grafiğinde kenar oluşmaz ve DFS bu durumu göremez. Böyle bir durumda tüm thread'ler aynı anda bekler ve sistem tamamen durur; kural bunu "sistem ilerlemiyor, olası kilitlenme" olarak raporlar. Deney 5'te C9 ve C10 A tamponunu sürekli boşalttığı için döngü hiç tamamen kapanmadı ve bu kural tetiklenmedi.

### Kurtarma: kurban seçimi

Kilitlenme bulununca izleyici döngüden tek bir "kurban" seçer: beklemeye en son başlayan thread. Kurban ikinci kilidi 50 ms'lik dilimlerle beklediği için isteği en geç 50 ms içinde görür. Elindeki kilidi bırakır ve 50–300 ms arası rastgele bir süre bekleyip yeniden dener. Döngüdeki diğer thread serbest kalan kilidi alır ve aktarımını tamamlar.

Tek kurban seçilmesinin nedeni ilk sürümde görüldü. O sürümde döngüdeki iki thread de 2 sn'lik zaman aşımına aynı anda düşüp birlikte geri çekiliyordu. Bıraktıkları kilidi aynı tipteki başka bir aktarıcı hemen alıyor ve yeni bir kilitlenme kuruyordu. Bu canlı kilitlenmede (livelock) aktarıcılar 60 sn boyunca hiç aktarım yapamadı. Kurban seçimiyle ve ilk kilidin beklemeden denenmesiyle aynı deneyde aktarım sayısı 0'dan 58'e çıktı.

İzleyici herhangi bir nedenle çalışmasa bile ikinci kilit en fazla 2 sn beklenir. Süre dolarsa thread yine geri çekilir, böylece program asla sonsuza kadar takılmaz. Deney 3'te bu güvenlik ağı yalnızca bir kez, programın kapanışı sırasında devreye girdi.

### Deney 3: kilitlenmenin oluşturulması ve yakalanması

Deney 3'te iki tip aktarıcı iki kilidi zıt sırada alır. A > C1 > B ve A > C2 > B önce A'yı, sonra B'yi kilitler. B > C3 > A ve B > C4 > A önce B'yi, sonra A'yı kilitler. İlk kilitten sonra 8 ms beklenir; bu da iki thread'in aynı anda birer kilit tutma ihtimalini artırır.

![C1 ve C3 birbirinin tuttuğu kilidi bekliyor: döngüsel bekleme](docs/img/kilitlenme_grafi.png)

*Şekil 1 – Deney 3'teki ilk kilitlenme (301. ms): kaynak ayırma grafiği ve bekleme grafiği.*

C1, A'yı tutup B'yi bekliyor; C3 ise B'yi tutup A'yı bekliyor. Bekleme grafiğindeki C1 → C3 → C1 döngüsü bu kilitlenmenin ta kendisidir.

Aşağıdaki log satırları, Deney 3'teki ilk kilitlenmenin oluşmasını, tespit edilmesini ve çözülmesini gösterir:

```text
[      8 ms] [C1  ] A kilidini tutuyor, B kilidini istiyor
[      8 ms] [C3  ] B kilidini tutuyor, A kilidini istiyor
[    301 ms] [DLK ] KILITLENME TESPIT EDILDI: C1 -> C3 -> C1 (toplam 1)
[    301 ms] [DLK ]   C1, B kaynagini 293 ms'dir bekliyor; B'nin sahibi C3
[    301 ms] [DLK ]   C3, A kaynagini 293 ms'dir bekliyor; A'nin sahibi C1
[    301 ms] [DLK ] KURTARMA: kurban C3 secildi, elindeki kilidi (B) birakmasi istendi
[    309 ms] [C3  ] Izleyici kurban secti (301 ms bekledi) -> GERI CEKILME, B birakiliyor
[    309 ms] [C3  ] B kilidini birakti
[    309 ms] [C1  ] B kilidini aldi
[    309 ms] [C1  ] A tamponundan 1155 tuketti (doluluk 1/5)
[    309 ms] [C1  ] B tamponuna 1155 uretti (doluluk 4/5)
```

Kilitlenme 8. ms'de oluştu ve izleyicinin ilk kontrolünde (301. ms) yakalandı. Kurban seçilen C3, 8 ms içinde B'yi bıraktı; C1 de B'yi alarak aktarımını tamamladı.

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

Yapılandırma dosyasında `deadlock: 1` anahtarı etkinleştirildi; `C1`–`C2` önce `A` sonra `B`, `C3`–`C4` ise önce `B` sonra `A` kilidini alıp ilk kilidi 8 ms bekletti. 60 saniye boyunca kilitlenme izleyicisi toplam **199 kilitlenme** (dakikada **198,0**) tespit etti ve tamamını kurban seçimi ve geri çekilme ile çözdü. Sistem tamamen kilitlenmeden çalışmayı sürdürebildi; ancak tespit/kurtarma döngülerinin maliyeti nedeniyle verim **4,5 öğe/sn**'ye düştü, ortalama bekleme **407,90 ms**'ye ve en uzun bloke süresi **7 246,0 ms**'ye yükseldi. CPU kullanımı **%1,1** ile en düşük değerde kaldı.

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

---

## f) Performans değerlendirmesi

*Hazırlayan: Rümeysa (Üye 3)*

Sistem yükle neredeyse doğrusal ölçeklendi: üretici sayısı 5 katına çıkınca verim de 195,6'dan 981,9 öğe/sn'ye çıktı. Kilitlenme ise verimi 4,5 öğe/sn'ye düşürdü. Tüm deneyler 60 sn sürdü; değerler programın sonunda yazdığı performans özetinden alındı.

### Metrik tablosu

| Deney | Yapılandırma | Verim (öğe/sn) | Ort. bekleme (ms) | En uzun bloke (ms) | Kilitlenme (adet / dk) | Kaynak çekişmesi | CPU |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 – Düşük yük | 2 üretici, 2 tüketici, A[6], hepsi 10 ms | 195,6 | 0,02 | 1,6 | 0 / 0 | 1 | %3,1 |
| 2 – Yüksek yük | 10 üretici, 10 tüketici, A[20], hepsi 10 ms | 981,9 | 0,01 | 4,2 | 0 / 0 | 4 | %10,0 |
| 3 – Zıt sırada kilit | 4 üretici, 4 aktarıcı (A↔B), 1 tüketici, A[5], B[5], deadlock:1 | 4,5 | 407,90 | 7 246,0 | 199 / 198,0 | 2 | %1,1 |
| 4 – Darboğaz | 4 üretici (50 ms), 10 tüketici (10 ms), A[5] | 78,7 | 58,31 | 2 996,1 | 0 / 0 | 1 | %2,8 |
| 5 – Döngüsel bağımlılık | 2 üretici (100 ms), 2 aktarıcı A→B, 6 aktarıcı B→A, 2 tüketici, A[5], B[5] | 58,6 | 79,85 | 4 402,7 | 0 / 0 | 22 | %2,7 |

Verim, saniyede tüketilen öğe sayısıdır; bir aktarıcının bir tampondan alıp diğerine taşıdığı her öğe de bir tüketim sayılır. Ortalama bekleme, tüm tampon işlemlerinin bekleme sürelerinin ortalamasıdır (beklemeden geçilen işlemler 0 ms olarak dahil). CPU kullanımı, sürecin kullanıcı + sistem CPU süresinin gerçek süreye oranıdır.

### Thread'lerin bekleme payı

![Darboğazda tüketiciler, kilitlenmede üreticiler zamanın %90'ından fazlasını bekledi](docs/img/bloke_payi.png)

*Şekil 2 – Thread grubunun toplam süresinin bloke geçen yüzdesi (deney çıktılarındaki performans özetlerinden hesaplandı).*

Darboğaz üreticideyse tüketiciler, kilitlenme varsa üreticiler bekledi. Normal yükte (Deney 1 ve 2) hiçbir grup zamanının %1'inden fazlasını beklemedi. Deney 3'te tüketici grubuna dört aktarıcı da dahildir.

### Düşük yük ve yüksek yük (Deney 1 ve 2)

Thread sayısı 5 katına çıkınca verim de 5,0 kat arttı. Her üretici 10 ms'de bir öğe ürettiği için teorik üst sınır 200 ve 1 000 öğe/sn'dir; iki deneyde de bu sınırın yaklaşık %98'ine ulaşıldı. Ortalama bekleme iki deneyde de en fazla 0,02 ms oldu. Yüksek yükte kaynağı bekleyen thread sayısı daha sık 3'ü geçti (çekişme 1 yerine 4 kez) ve en uzun bekleme 1,6'dan 4,2 ms'ye çıktı, ama bu verimi etkilemedi.

### Darboğaz (Deney 4)

Verim 78,7 öğe/sn ile üreticilerin hızına eşit çıktı: 4 üretici 50 ms'de bir öğe ürettiği için sisteme saniyede en fazla 80 öğe girebilir. 10 tüketicinin kapasitesi saniyede 1 000 öğedir, bu yüzden tüketiciler zamanlarının %92'sini boş tamponu bekleyerek geçirdi. Bekleme tüketiciler arasında da eşit dağılmadı: C1–C4 591'er öğe alırken C9 ve C10 372 ve 378 öğe alabildi ve 3 sn'ye varan sürelerle bekledi.

### Kilitlenme (Deney 3)

Zıt sırada kilit alma, 60 sn'de 199 kilitlenme (dakikada 198) üretti ve verimi 4,5 öğe/sn'ye düşürdü. Her kilitlenme tespit edilip çözülene kadar 250–300 ms sürdü ve yenisi hemen ardından geldi. Kilitli aktarıcılar A ve B kilitlerini bu süre boyunca tuttuğu için üreticiler zamanlarının %97'sini bekleyerek geçirdi: her üretici 27–81 öğe üretebildi, Deney 1'de ise 5 870 öğe üretmişti. Aktarımların neredeyse tümü B'den A'ya oldu (C3: 31, C4: 26). A'dan B'ye aktaranlar (C1: 1, C2: 0) neredeyse hiç aktaramadı, çünkü B tamponu üreticiler tarafından sürekli dolu tutuldu.

### Döngüsel bağımlılık (Deney 5)

Sisteme saniyede 20 öğe girdi (2 üretici, 100 ms), ama tüketim sayısı 3 526 oldu. Bunun nedeni öğelerin A → B → A döngüsünde birkaç kez dolaşmasıdır; C9 ve C10 bir öğeyi alınca öğe döngüden çıkar. B tamponunu yalnızca iki aktarıcı beslediği, altı aktarıcı ise B'den okuduğu için B'de 22 kez kaynak çekişmesi raporlandı. C5–C8 4,4 sn'ye varan sürelerle bekledi. Gerçek kilitlenme oluşmadı, çünkü C9 ve C10 A'yı sürekli boşalttı ve döngü hiç tamamen kapanmadı.

### CPU kullanımı

CPU kullanımı tüm deneylerde en fazla %10 oldu, çünkü thread'ler zamanlarının çoğunu uyuyarak ya da semaforda bekleyerek geçirir. En yüksek değer, en çok işin yapıldığı Deney 2'de (%10,0) görüldü. Kilitlenme deneyinde CPU %1,1'e düştü: thread'ler kilit beklerken işlemci harcamaz.

---

## g) Sonuç

*Hazırlayan: Rüveyda Arslan (Üye 1)*

Bu projede C ve POSIX thread'leri kullanılarak, yapılandırma dosyasıyla tanımlanan üretici, tüketici ve aktarıcı thread'lerin iki sınırlı tampon üzerinde eşzamanlı çalıştığı bir sistem geliştirildi. Şartnamede istenen bileşenlerin tamamı gerçekleştirildi: sınırlı tampon, mutex ve semaforlarla senkronizasyon, yapılandırma ayrıştırıcısı, zaman damgalı loglama, bekleme grafiğine dayalı kilitlenme tespiti ve performans ölçümü. Proje Makefile ile uyarısız derlenmekte ve beş deneyin tamamı 60'ar saniye boyunca sorunsuz çalışıp düzgün şekilde sonlanmaktadır.

Deneylerden elde edilen başlıca sonuçlar şunlardır:

- **Doğru senkronizasyon yükle birlikte ölçeklenir.** Normal yükte thread sayısı beş katına çıktığında verim de yaklaşık beş kat arttı ve teorik sınıra çok yaklaştı. Thread'lerin bekleme süreleri ise ihmal edilebilir düzeyde kaldı. Kritik bölgenin kısa tutulması ve beklemelerin semaforlarda kilit tutulmadan yapılması bu sonucun temel nedenidir.
- **Sistemin hızı en yavaş aşamayla sınırlıdır.** Darboğaz deneyinde tüketici sayısı fazla olmasına rağmen verim, yavaş üreticilerin hızını aşamadı ve tüketiciler zamanlarının büyük bölümünü boş tamponu bekleyerek geçirdi. Kaynak eklemek, darboğaz olmayan aşamada verimi artırmaz.
- **Kilit alma sırası hayati önem taşır.** Kilitlerin zıt sırada alındığı Deney 3'te kilitlenmeler sürekli tekrarlandı ve verim dramatik biçimde düştü. Tespit ve kurtarma mekanizması sayesinde sistem tamamen durmadı. Ancak kilitlenmeyi sonradan çözmek, ortaya çıkmasını engellemekten çok daha pahalıdır.
- **Döngüsel bağımlılık her zaman kilitlenme demek değildir.** Deney 5'te veri A ve B tamponları arasında döngü halinde dolaştığı halde kilitlenme oluşmadı. Bunun nedeni, döngüden veri çeken tüketicilerin tamponların aynı anda dolmasını engellemesiydi. Bekleme ve kaynak çekişmesi ise belirgin şekilde arttı.

Proje süresince edinilen en önemli deneyim, eşzamanlı programlarda hataların sonuç sayılarına her zaman yansımadığıdır. Ayrıntılı ve zaman damgalı loglar, hem hataların bulunmasında hem de sistemin davranışının açıklanmasında vazgeçilmez oldu.

Sistem şu yönlerde geliştirilebilir:

- Kilitlenmeyi tespit edip çözmek yerine, tüm thread'lerin kilitleri **sabit bir genel sırada** almasıyla kilitlenme baştan önlenebilir.
- Zaman aşımlı dilimlerle bekleme yerine **koşul değişkenleri** kullanılarak kapanış sırasında bekleyen thread'ler doğrudan uyandırılabilir.
- Thread sayısı çalışma sırasında yüke göre **dinamik olarak** artırılıp azaltılabilir.
