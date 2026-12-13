# ============================================================
# Makefile - Thread Pool (İşletim Sistemleri Dönem Projesi)
# Kullanım:
#   make        -> projeyi derler, "threadpool" dosyasını üretir
#   make clean  -> derleme çıktılarını siler
#   make run    -> derleyip örnek config ile çalıştırır
# ============================================================

# Derleyici ve bayraklar
CC      = gcc
CFLAGS  = -Wall -Wextra -g -pthread -Isrc -Isrc/common
LDFLAGS = -pthread

# src/ ve src/common/ altındaki tüm .c dosyalarını otomatik bul
SRCS = $(wildcard src/*.c) $(wildcard src/common/*.c)

# Her .c dosyası için build/ klasöründe bir .o dosyası üret
OBJS = $(patsubst src/%.c,build/%.o,$(SRCS))

# Üretilecek çalıştırılabilir dosyanın adı
TARGET = threadpool

# Varsayılan hedef
all: $(TARGET)

# Tüm .o dosyalarını birleştirip çalıştırılabilir dosyayı oluştur
$(TARGET): $(OBJS)
	$(CC) $(OBJS) -o $@ $(LDFLAGS)

# Her .c dosyasını ayrı ayrı .o dosyasına derle
build/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# Derleme çıktılarını temizle
clean:
	rm -rf build $(TARGET)

# Örnek yapılandırma ile çalıştır
run: $(TARGET)
	./$(TARGET) configs/ornek.txt

.PHONY: all clean run