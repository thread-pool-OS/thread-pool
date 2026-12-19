# Thread Pool – İşletim Sistemleri Dönem Projesi Raporu

**Grup:** Rüveyda (Üye 1), Elif (Üye 2), Rümeysa (Üye 3)
**Repo:** https://github.com/thread-pool-OS/thread-pool

> Bu dosya grubun ortak raporudur. Her üye kendi bölümünü ilgili başlığın altına ekler.
> Raporda kod bulunmaz; yalnızca açıklama, şema, tablo ve grafik yer alır.

---

## a) [Bölüm başlığı]

*Hazırlayan: ...*

> Bu bölüm henüz eklenmedi.

---

## b) [Bölüm başlığı]

*Hazırlayan: ...*

> Bu bölüm henüz eklenmedi.

---

## c) [Bölüm başlığı]

*Hazırlayan: ...*

> Bu bölüm henüz eklenmedi.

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

## e) [Bölüm başlığı]

*Hazırlayan: ...*

> Bu bölüm henüz eklenmedi.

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

## g) [Bölüm başlığı]

*Hazırlayan: ...*

> Bu bölüm henüz eklenmedi.
