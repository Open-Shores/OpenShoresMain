.PHONY: linux-package win-package release-package

linux-package: _linux-docker-clients
	bash docker/linux/package.sh "$(CONFIG)"

win-package: win
	HAZERON_MINGW_IMAGE="$(WINDOWS_IMAGE)" \
		bash docker/windows/package.sh "$(CONFIG)"

release-package: linux-package win-package
