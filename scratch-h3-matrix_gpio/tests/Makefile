ROOT := ../..
CPPFLAGS += -DDMXNODE_PORTS=25 -DNODE_E131 -I../include -I$(ROOT)/common/include \
            -I$(ROOT)/lib-configstore/include -I$(ROOT)/lib-dmxnode/include \
            -I$(ROOT)/lib-rgbpanel/include -I$(ROOT)/lib-device/include

.PHONY: test
test:
	mkdir -p ../build_h3/tests
	$(CXX) -std=c++23 $(CPPFLAGS) $(CXXFLAGS) mapping.cpp ../lib/rgbpaneldmx.cpp \
	    $(ROOT)/lib-rgbpanel/src/rgbpanel.cpp -o ../build_h3/tests/mapping.elf
	../build_h3/tests/mapping.elf
	../build_h3/tests/mapping.elf stack
	$(CXX) -std=c++23 -O3 $(CPPFLAGS) $(CXXFLAGS) -I$(ROOT)/lib-rgbpanel/src/h3 \
	    pairedpwm.cpp -o ../build_h3/tests/pairedpwm.elf
	../build_h3/tests/pairedpwm.elf
	$(CXX) -std=c++23 -O3 -DTEST_STACK $(CPPFLAGS) $(CXXFLAGS) -I$(ROOT)/lib-rgbpanel/src/h3 \
	    pairedpwm.cpp -o ../build_h3/tests/stackpwm.elf
	../build_h3/tests/stackpwm.elf
