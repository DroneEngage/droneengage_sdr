# standalone unit tests for de_sdr - no SoapySDR/liquid/FFTW needed
# (the detector + radius estimator are pure logic).

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -Wall -I../src

all: test_sdr_detector

test_sdr_detector: test_sdr_detector.cpp ../src/sdr/sdr_detector.cpp ../src/sdr/sdr_detector.hpp ../src/sdr/sdr_radius.hpp
	$(CXX) $(CXXFLAGS) test_sdr_detector.cpp ../src/sdr/sdr_detector.cpp -o test_sdr_detector

run: test_sdr_detector
	./test_sdr_detector

clean:
	rm -f test_sdr_detector

.PHONY: all run clean
