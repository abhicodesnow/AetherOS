# 003 · Process-local capabilities

AetherOS gives a service the particular resources it needs at launch. The console, a memory region, and one endpoint can be handed to separate processes. No global user identity authorizes arbitrary device or memory access.

A small fixed table makes validation constant time and bounds the per-process cost. Its capacity is a deliberate constraint. The receiving process can exhaust its own table. An unaccepted transfer must fail for both ends without silently delivering an unprotected object. Epoch-based revocation affects all other tokens to the object. Subtree revocation would require tracking derivation relationships.

The kernel handles scheduling, address spaces, interrupt acknowledgment and capabilities. Device protocols and filesystem parsers run in isolated tasks. This keeps parser faults outside the kernel at the cost of more context switches, explicit sharing and service recovery logic.
