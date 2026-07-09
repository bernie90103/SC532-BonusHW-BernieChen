CC = gcc
CFLAGS = -Wall -Wextra -std=c11 -pthread
TARGET = bonus_hw
SOURCES = bonus_hw.c
ZIP = bonusHW.zip

.PHONY: all clean run zip

all: $(TARGET)

$(TARGET): $(SOURCES)
	$(CC) $(CFLAGS) $(SOURCES) -o $(TARGET)

run: $(TARGET)
	./$(TARGET)

zip: clean
	cd .. && zip -r bonusHW/$(ZIP) bonusHW -x "bonusHW/$(ZIP)" "bonusHW/.git/*" "bonusHW/bonus_hw" "bonusHW/bonus_output.txt" "bonusHW/bonus_hw_learning_guide.html"

clean:
	rm -f $(TARGET) bonus_output.txt $(ZIP)
