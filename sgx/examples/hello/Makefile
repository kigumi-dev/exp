# Code generation still runs here: the module does not compile until sgxgen has written the
# boundary packages, so it cannot be a step inside build.kg. Everything after that is build.kg.

SGX    := ../..
SCHEMA := build/schema.json
KEY    := signing_key.pem

.PHONY: all gen gen-hw run aot image symbols clean

all: gen run

$(SCHEMA): enclave/hello.kg hostcalls/hostcalls.kg
	mkdir -p build
	kigumi schema --ir=false --allow-errors . > $(SCHEMA)

gen: $(SCHEMA)
	kigumi run $(SGX)/cmd/sgxgen/main.kg $(SCHEMA) sim hellosgx/enclave hellosgx/hostcalls hellosgx/bridge enclave bridge

# The hardware bridge is a second package; the app that uses it needs a machine with /dev/sgx_enclave.
gen-hw: $(SCHEMA)
	kigumi run $(SGX)/cmd/sgxgen/main.kg $(SCHEMA) hw hellosgx/enclave hellosgx/hostcalls hellosgx/bridgehw enclave bridgehw cmd/enclave

run: gen
	kigumi run cmd/app/main.kg

aot: gen
	kigumi build --out-dir build .
	./build/app

$(KEY):
	openssl genrsa -3 -out $(KEY) 3072

# App, enclave archive, ELF, SGXS and signature in one build graph.
image: gen gen-hw $(KEY)
	kigumi build --out-dir build .
	$(SGX)/trts/check_symbols.sh build/enclave.a

# Names any libc function the Kigumi runtime started calling that trts does not implement.
symbols: build/enclave.a
	$(SGX)/trts/check_symbols.sh build/enclave.a

clean:
	rm -rf build enclave/dispatch.kg enclave/outside bridge bridgehw cmd/enclave
