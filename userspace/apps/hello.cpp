extern "C" {
__attribute__((import_module("aether"), import_name("write")))
int write_message(int handle, const char* text, int length);

int run(int console) {
    static const char greeting[] = "Hello from WebAssembly on AetherOS!\n";
    return write_message(console, greeting, sizeof(greeting) - 1);
}

static volatile unsigned counter = 1;
unsigned value() { return counter; }
unsigned increment() {
    counter = counter + 1;
    return counter;
}
}
