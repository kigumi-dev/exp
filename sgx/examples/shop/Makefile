# Simulation-only build. The hello example shows the hardware image and signing steps.

SGX    := ../..
SCHEMA := build/schema.json

.PHONY: all gen run aot clean

all: gen run

$(SCHEMA): enclave/shop.kg hostcalls/hostcalls.kg
	mkdir -p build
	kigumi schema --ir=false --allow-errors . > $(SCHEMA)

gen: $(SCHEMA)
	kigumi run $(SGX)/cmd/sgxgen/main.kg $(SCHEMA) sim shopsgx/enclave shopsgx/hostcalls shopsgx/bridge enclave bridge

run: gen
	kigumi run cmd/app/main.kg

aot: gen
	kigumi build -o build/app cmd/app/main.kg
	./build/app

clean:
	rm -rf build enclave/dispatch.kg enclave/outside bridge
