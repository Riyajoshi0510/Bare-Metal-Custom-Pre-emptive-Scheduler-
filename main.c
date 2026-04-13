/**********************************************************************
 * Bare-Metal Preemptive Scheduler (Cortex-M4 - STM32F401)
 * Features:
 * - 8 Tasks max
 * - PSP-based execution
 * - SysTick (1kHz) preemption
 * - PendSV context switching
 * - Manual stack initialization
 * - AAPCS compliant context save/restore
 **********************************************************************/

#include <stdint.h>

/* ================= CONFIG ================= */

#define MAX_TASKS   8
#define STACK_SIZE  256

/* ================= TCB ================= */

typedef struct {
    uint32_t *sp;
    uint32_t stack[STACK_SIZE];
} TCB_t;

/* ================= GLOBALS ================= */

TCB_t tcb_array[MAX_TASKS];

uint32_t current_task = 0;
uint32_t total_tasks  = 0;

/* ================= HARDWARE REGISTERS ================= */

#define SYSTICK_CTRL   (*(volatile uint32_t*)0xE000E010)
#define SYSTICK_LOAD   (*(volatile uint32_t*)0xE000E014)
#define SYSTICK_VAL    (*(volatile uint32_t*)0xE000E018)

#define ICSR           (*(volatile uint32_t*)0xE000ED04)
#define SHPR3          (*(volatile uint32_t*)0xE000ED20)

/* ================= FUNCTION PROTOTYPES ================= */

void scheduler_init(void);
int  create_task(void (*task_func)(void));
void start_scheduler(void);

uint32_t* get_next_task_sp(void);

/* Assembly functions */
__attribute__((naked)) void PendSV_Handler(void);
__attribute__((naked)) void start_first_task(uint32_t *sp);

/* ================= SCHEDULER INIT ================= */

void scheduler_init(void)
{
    /* Set PendSV lowest priority */
    SHPR3 |= (0xFF << 16);

    /* SysTick: 84MHz / 1000 = 84000 */
    SYSTICK_LOAD = 84000 - 1;
    SYSTICK_VAL  = 0;

    /* ENABLE | TICKINT | CLKSOURCE */
    SYSTICK_CTRL = 7;
}

/* ================= TASK CREATION ================= */

int create_task(void (*task_func)(void))
{
    if (total_tasks >= MAX_TASKS)
        return -1;

    TCB_t *tcb = &tcb_array[total_tasks];

    uint32_t *sp = &(tcb->stack[STACK_SIZE]);

    /* Hardware stack frame */
    *(--sp) = 0x01000000;          // xPSR
    *(--sp) = (uint32_t)task_func; // PC
    *(--sp) = 0xFFFFFFFD;          // LR (return to thread, PSP)

    *(--sp) = 0x12121212; // R12
    *(--sp) = 0x03030303; // R3
    *(--sp) = 0x02020202; // R2
    *(--sp) = 0x01010101; // R1
    *(--sp) = 0x00000000; // R0

    /* Software saved registers R4–R11 */
    for (int i = 0; i < 8; i++)
        *(--sp) = 0;

    tcb->sp = sp;

    total_tasks++;
    return 0;
}

/* ================= START SCHEDULER ================= */

void start_scheduler(void)
{
    current_task = 0;
    start_first_task(tcb_array[0].sp);
}

/* ================= ROUND ROBIN ================= */

uint32_t* get_next_task_sp(void)
{
    current_task = (current_task + 1) % total_tasks;
    return tcb_array[current_task].sp;
}

/* ================= SYSTICK ================= */

void SysTick_Handler(void)
{
    /* Trigger PendSV */
    ICSR |= (1 << 28);
}

/* ================= CONTEXT SWITCH ================= */

__attribute__((naked)) void PendSV_Handler(void)
{
    __asm volatile
    (
        "MRS R0, PSP                 \n"
        "CBZ R0, skip_save           \n"

        "STMDB R0!, {R4-R11}         \n"

        "LDR R1, =tcb_array          \n"
        "LDR R2, =current_task       \n"
        "LDR R3, [R2]                \n"
        "LSLS R3, R3, #10            \n" // offset = idx * sizeof(TCB) approx
        "ADD R1, R1, R3              \n"
        "STR R0, [R1]                \n"

        "skip_save:                  \n"

        "BL get_next_task_sp         \n"

        "LDR R1, =tcb_array          \n"
        "LDR R2, =current_task       \n"
        "LDR R3, [R2]                \n"
        "LSLS R3, R3, #10            \n"
        "ADD R1, R1, R3              \n"
        "LDR R0, [R1]                \n"

        "LDMIA R0!, {R4-R11}         \n"

        "MSR PSP, R0                 \n"

        "BX LR                       \n"
    );
}

/* ================= FIRST TASK START ================= */

__attribute__((naked)) void start_first_task(uint32_t *sp)
{
    __asm volatile
    (
        "MSR PSP, R0            \n"
        "MOV R0, #2             \n"
        "MSR CONTROL, R0        \n"
        "ISB                    \n"

        "POP {R4-R11}           \n"
        "POP {R0-R3, R12, LR, PC, xPSR} \n"
    );
}

/* ================= USER TASKS ================= */

void task1(void)
{
    while (1)
    {
        for (volatile int i = 0; i < 100000; i++);
    }
}

void task2(void)
{
    while (1)
    {
        for (volatile int i = 0; i < 200000; i++);
    }
}

/* ================= MAIN ================= */

int main(void)
{
    scheduler_init();

    create_task(task1);
    create_task(task2);

    start_scheduler();

    while (1);
}
