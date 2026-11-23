# standalone unit tests for de_sdr - no SoapySDR/liquid/FFTW needed
# (the detector + radius estimator are pure logic).

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -Wall -I../src

all: test_sdr_detector

test_sdr_detector: test_sdr_detector.cpp ../src/sdr/sdr_detector.cpp ../src/sdr/sdr_detector.hpp ../src/sdr/sdr_radius.hpp
	$(CXX) $(CXXFLAGS) test_sdr_detector.cpp ../src/sdr/sdr_detector.cpp -o test_sdr_detector

# virtualSDR simulation test - needs fftw3f (the virtual device output is
# verified through the real FFT + bar pipeline, no SoapySDR needed)
test_virtual_sdr: test_virtual_sdr.cpp ../src/sdr/sdr_virtual.cpp ../src/sdr/sdr_virtual.hpp ../src/sdr/sdr_detector.cpp ../src/sdr/sdr_sim.cpp ../src/sdr/sdr_sim.hpp ../src/de_common/de_sim/de_sensor_driver_base.cpp ../src/de_common/de_sim/de_sim_context.cpp ../src/de_common/de_sim/de_sim_feed.cpp ../src/de_common/de_sim/de_truth_writer.cpp
	$(CXX) $(CXXFLAGS) -pthread test_virtual_sdr.cpp ../src/sdr/sdr_virtual.cpp ../src/sdr/sdr_detector.cpp ../src/sdr/sdr_sim.cpp ../src/de_common/de_sim/de_sensor_driver_base.cpp ../src/de_common/de_sim/de_sim_context.cpp ../src/de_common/de_sim/de_sim_feed.cpp ../src/de_common/de_sim/de_truth_writer.cpp ../src/de_common/helpers/helpers.cpp -lfftw3f -o test_virtual_sdr

# GL-0182: the stream error budget (pure logic, injected time)
test_sdr_read_guard: test_sdr_read_guard.cpp ../src/sdr/sdr_read_guard.hpp
	$(CXX) $(CXXFLAGS) test_sdr_read_guard.cpp -o test_sdr_read_guard

run: test_sdr_detector
	./test_sdr_detector

run_virtual: test_virtual_sdr
	./test_virtual_sdr

run_guard: test_sdr_read_guard
	./test_sdr_read_guard

clean:
	rm -f test_sdr_detector test_virtual_sdr test_sdr_read_guard

.PHONY: all run run_virtual clean
