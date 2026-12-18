ROOT := ../..
CPPFLAGS += -DDMXNODE_PORTS=25 -DNODE_E131 -I../include -I$(ROOT)/common/include \
            -I$(ROOT)/lib-configstore/include -I$(ROOT)/lib-dmxnode/include \
            -I$(ROOT)/lib-rgbpanel/include -I$(ROOT)/lib-device/include -I$(ROOT)/lib-rgbpanel/src/h3

.PHONY: test
test:
	mkdir -p ../build_h3/tests
	$(CXX) -std=c++23 $(CPPFLAGS) $(CXXFLAGS) mapping.cpp ../lib/rgbpaneldmx.cpp \
	    $(ROOT)/lib-rgbpanel/src/rgbpanel.cpp -o ../build_h3/tests/mapping.elf
	../build_h3/tests/mapping.elf
	../build_h3/tests/mapping.elf stack
	$(CXX) -std=c++23 -O3 $(CPPFLAGS) $(CXXFLAGS) \
	    pairedpwm.cpp -o ../build_h3/tests/pairedpwm.elf
	../build_h3/tests/pairedpwm.elf
	$(CXX) -std=c++23 -O3 -DTEST_STACK $(CPPFLAGS) $(CXXFLAGS) \
	    pairedpwm.cpp -o ../build_h3/tests/stackpwm.elf
	../build_h3/tests/stackpwm.elf
	$(CXX) -std=c++23 -O2 $(CPPFLAGS) $(CXXFLAGS) -I$(ROOT)/lib-network/src/emac/h3 -pthread \
	    h3queue.cpp -o ../build_h3/tests/h3queue.elf
	../build_h3/tests/h3queue.elf

.PHONY: test-neon
test-neon:
	mkdir -p ../build_h3/tests
	arm-none-eabi-g++ -std=gnu++23 -O3 -DNDEBUG -marm -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard \
	    -fno-exceptions -fno-rtti -fno-tree-loop-distribute-patterns -nostdlib -Wl,-e,_start $(CPPFLAGS) \
	    packedpwm.cpp -o ../build_h3/tests/packedpwm.elf
	qemu-arm -cpu cortex-a7 ../build_h3/tests/packedpwm.elf
