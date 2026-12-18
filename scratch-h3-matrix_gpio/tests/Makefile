ROOT := ../..
CPPFLAGS += -DDMXNODE_PORTS=13 -DNODE_E131 -I../include -I$(ROOT)/common/include \
            -I$(ROOT)/lib-configstore/include -I$(ROOT)/lib-dmxnode/include \
            -I$(ROOT)/lib-rgbpanel/include -I$(ROOT)/lib-device/include

.PHONY: test
test:
	mkdir -p ../build_h3/tests
	$(CXX) -std=c++23 $(CPPFLAGS) $(CXXFLAGS) mapping.cpp ../lib/rgbpaneldmx.cpp \
	    $(ROOT)/lib-rgbpanel/src/rgbpanel.cpp -o ../build_h3/tests/mapping.elf
	../build_h3/tests/mapping.elf
