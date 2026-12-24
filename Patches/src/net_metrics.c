/* Ethernet frame counters at the 5960 NIC receive and TX completion paths. */
#include "dash5960.h"
volatile DWORD patch_net_rx_bytes, patch_net_tx_bytes;
volatile DWORD patch_net_rx_packets, patch_net_tx_packets;

void __attribute__((naked)) patch_net_receive(void)
{
    /* ECX is the completed descriptor flags and frame length. Replay TEST. */
    __asm__ volatile("pushfl; pushl %eax; testl $0x10000,%ecx; jz 1f; "
                     "testl $0x40000000,%ecx; jnz 1f; movl %ecx,%eax; "
                     "andl $0xffff,%eax; lock addl %eax,patch_net_rx_bytes; "
                     "lock incl patch_net_rx_packets; 1: popl %eax; popfl; "
                     "testl $0x10000,%ecx; pushl $0x136d84; retl");
}

void __attribute__((naked)) patch_net_transmit(void)
{
    /* EAX is the complete frame length; EBX is the completed descriptor. */
    __asm__ volatile("pushfl; testb $0x40,7(%ebx); jnz 1f; "
                     "lock addl %eax,patch_net_tx_bytes; "
                     "lock incl patch_net_tx_packets; 1: popfl; "
                     "pushl $1; pushl %eax; movl %esi,%ecx; "
                     "pushl $0x136f3b; retl");
}
