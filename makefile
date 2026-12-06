# The build lives in source/; this just forwards to it, so `make` works from here too.

default:
	$(MAKE) -C source

%:
	$(MAKE) -C source $@

.PHONY: default
