EXTERNAL_PLUGINS+=r2garlic

.PHONY: r2garlic

r2garlic: p/r2garlic
	$(MAKE) -C $< garlic-source

deps.mk r2plugins.h static.cfg p/meson.build: | r2garlic

p/r2garlic:
	git clone https://github.com/radareorg/r2garlic $@
