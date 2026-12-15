// Each WASM import must be provisioned by the host of this particular module.
__attribute__((import_module("aether"), import_name("write")))
extern int write_message(int handle, const char* text, int length);

int run(int console) {
    static const char greeting[] = "Hello from WebAssembly on AetherOS!\n";
    return write_message(console, greeting, sizeof(greeting) - 1);
}
