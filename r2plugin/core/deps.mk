R2GARLIC_CORE_WD=$(LIBR)/xps/p/r2garlic
R2GARLIC_SUBPROJECTS=$(R2GARLIC_CORE_WD)/subprojects
R2GARLIC_DEP=$(R2GARLIC_SUBPROJECTS)/$(shell sed -n 's/^directory = //p' $(R2GARLIC_SUBPROJECTS)/garlic.wrap)
R2GARLIC_C_SRCS=$(addprefix $(R2GARLIC_DEP)/,$(shell cat $(R2GARLIC_SUBPROJECTS)/packagefiles/garlic/sources.txt))
R2GARLIC_INCLUDES=$(R2GARLIC_CORE_WD)/src $(R2GARLIC_DEP)/src $(sort $(dir $(R2GARLIC_C_SRCS)))

CFLAGS+=-D_GNU_SOURCE -DGARLIC_NO_MAIN $(addprefix -I,$(R2GARLIC_INCLUDES))
CFLAGS+=-Wno-unused-variable -Wno-unused-function -Wno-unused-parameter
CFLAGS+=-Wno-unused-but-set-variable -Wno-implicit-function-declaration
CFLAGS+=-Wno-incompatible-pointer-types -Wno-misleading-indentation -Wno-format

R2GARLIC_CORE_OBJ=$(R2GARLIC_C_SRCS:.c=.o) \
	$(R2GARLIC_CORE_WD)/src/r2garlic.o \
	$(R2GARLIC_CORE_WD)/src/memstream.o

EXTERNAL_STATIC_OBJS+=$(R2GARLIC_CORE_OBJ)
