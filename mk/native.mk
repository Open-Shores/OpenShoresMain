.PHONY: _native-configure

_native-configure:
	$(CMAKE) -S . -B "$(NATIVE_BUILD_DIR)" -G "$(GENERATOR)" \
		-DCMAKE_BUILD_TYPE=$(CMAKE_BUILD_TYPE)

define run_native_build
$(CMAKE) --build "$(NATIVE_BUILD_DIR)" --target $(1) \
	--parallel "$(PARALLEL)"
endef
