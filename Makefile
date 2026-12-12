GCC      = nspire-gcc
LD       = nspire-ld
GENZEHN  = genzehn
MAKEPRG  = make-prg

TARGET   = GlowHome
OBJS     = main.o graphics.o

CFLAGS   = -Wall -Wextra -O3 -mcpu=arm926ej-s -ffast-math
LDFLAGS  = -lm

all: $(TARGET).tns

%.o: %.c graphics.h
	$(GCC) $(CFLAGS) -c $< -o $@

$(TARGET).elf: $(OBJS)
	$(LD) $(OBJS) -o $@ $(LDFLAGS)

$(TARGET).zehn: $(TARGET).elf
	$(GENZEHN) --input $< --output $@ --name "$(TARGET)" --uses-lcd-blit true

$(TARGET).tns: $(TARGET).zehn
	$(MAKEPRG) $< $@

clean:
	rm -f $(OBJS) $(TARGET).elf $(TARGET).zehn $(TARGET).tns

.PHONY: all clean
