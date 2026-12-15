section .rodata
global embedded_demo, embedded_demo_end
embedded_demo: incbin "demo.wasm"
embedded_demo_end:
