#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "can_types.h" 
#include "can.h"
#include "stm32f446xx.h"
#include "can_timing.h"
#include "can_util.h"
#include "ringbuf.h"
#include "timestamp.h"

#define CAN_FILTER_BANK_COUNT    14U
#define CAN_FILTER_FINIT         (1U << 0U)
#define CAN_FILTER_IDE_BIT       (1U << 2U)

static CAN_TypeDef *s_can = NULL ;
static RingBuffer_t s_rx_buffer;
static can_rx_stats_t s_rx_stats;
static bool s_auto_bus_off_recovery = false;


// Put one pin in alternate-function mode.  pupd: 0 none, 1 pull-up, 2 pull-down 
static void can_gpio_af(GPIO_TypeDef *port, uint32_t pin, uint32_t af, uint32_t pupd)
{
    uint32_t sh2 = pin * 2U;
    uint32_t sh4 = (pin & 7U) * 4U;

    port->MODER   = (port->MODER   & ~(3U << sh2)) | (2U   << sh2);   // AF mode   
    port->OTYPER &= ~(1U << pin);                                     // push-pull 
    port->OSPEEDR = (port->OSPEEDR & ~(3U << sh2)) | (2U   << sh2);   // fast      
    port->PUPDR   = (port->PUPDR   & ~(3U << sh2)) | (pupd << sh2);
    port->AFR[pin >> 3] = (port->AFR[pin >> 3] & ~(0xFU << sh4)) | (af << sh4);
}

status can_init(const can_config_t *cfg) 
{
    can_bit_timing_t t;
    status    st;

    // 1. validate and compute timing before touching hardware 
    if ((cfg == NULL) || (cfg->instance != CAN_INSTANCE_1)) {
        return INVALID_PARAM;
    }

    s_rx_buffer.head            = 0 ;
    s_rx_buffer.tail            = 0 ;
    s_rx_stats.rx_frames        = 0 ;
    s_rx_stats.queued_frames    = 0 ;
    s_rx_stats.dropped_frames   = 0 ;
    s_rx_stats.fifo_overruns    = 0 ;


    st = can_calc_bit_timing(cfg->pclk1_hz, cfg->bitrate, cfg->sample_permille, &t);
    if (st != OK) {
        return st;
    }

    s_auto_bus_off_recovery = cfg->auto_bus_off_recovery;

    // 2. select peripheral 
    s_can = CAN1 ; 
    
    // 3. clocks 
    RCC->APB1ENR |= RCC_APB1ENR_CAN1EN;
    if (cfg->pins == CAN_PINS_PA11_PA12) {
        RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
    } else {
        RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;
    }
    (void)RCC->APB1ENR;     // read-back = short delay 

    // 4. pins (AF9); RX pulled up so a disconnected line reads recessive 
    if (cfg->pins == CAN_PINS_PA11_PA12) {
        can_gpio_af(GPIOA, 11U, 9U, 1U);            // RX 
        can_gpio_af(GPIOA, 12U, 9U, 0U);            // TX 
    } else {
        can_gpio_af(GPIOB, 8U, 9U, 1U);             // RX 
        can_gpio_af(GPIOB, 9U, 9U, 0U);             // TX 
    }

    // 5. master reset: known register state, peripheral ends up in sleep 
    s_can->MCR |= CAN_MCR_RESET;
    st = can_wait_flag(&s_can->MCR, CAN_MCR_RESET, false, CAN_WAIT_TIMEOUT_ITER);
    if (st != OK) { s_can = NULL; return st; }

    // 6. leave sleep, then request init mode 
    s_can->MCR &= ~CAN_MCR_SLEEP;
    st = can_wait_flag(&s_can->MSR, CAN_MSR_SLAK, false, CAN_WAIT_TIMEOUT_ITER);
    if (st != OK) { s_can = NULL; return st; }

    s_can->MCR |= CAN_MCR_INRQ;
    st = can_wait_flag(&s_can->MSR, CAN_MSR_INAK, true, CAN_WAIT_TIMEOUT_ITER);
    if (st != OK) { s_can = NULL; return st; }

    // 7. MCR option bits (read-modify-write keeps INRQ set) 
    uint32_t mcr = s_can->MCR;
    mcr &= ~(CAN_MCR_TTCM | CAN_MCR_ABOM | CAN_MCR_AWUM |
             CAN_MCR_NART | CAN_MCR_RFLM | CAN_MCR_TXFP | CAN_MCR_DBF);
    if (cfg->time_triggered)        { mcr |= CAN_MCR_TTCM; }
    if (cfg->auto_bus_off_recovery) { mcr |= CAN_MCR_ABOM; }
    if (cfg->auto_wakeup)           { mcr |= CAN_MCR_AWUM; }
    if (!cfg->auto_retransmit)      { mcr |= CAN_MCR_NART; }   // inverted logic 
    if (cfg->rx_fifo_locked)        { mcr |= CAN_MCR_RFLM; }
    if (cfg->tx_by_request_order)   { mcr |= CAN_MCR_TXFP; }
    if (cfg->debug_freeze)          { mcr |= CAN_MCR_DBF;  }
    s_can->MCR = mcr;

    // 8. bit timing + test mode, written as one assignment 
    uint32_t btr = ((uint32_t)t.brp << CAN_BTR_BRP_Pos) |
                   ((uint32_t)t.ts1 << CAN_BTR_TS1_Pos) |
                   ((uint32_t)t.ts2 << CAN_BTR_TS2_Pos) |
                   ((uint32_t)t.sjw << CAN_BTR_SJW_Pos);
    if ((cfg->mode == CAN_MODE_LOOPBACK) || (cfg->mode == CAN_MODE_SILENT_LOOPBACK)) {
        btr |= CAN_BTR_LBKM;
    }
    if ((cfg->mode == CAN_MODE_SILENT) || (cfg->mode == CAN_MODE_SILENT_LOOPBACK)) {
        btr |= CAN_BTR_SILM;
    }
    s_can->BTR = btr;

    return OK;      // stays in init mode; can_start() leaves it 
}  



status can_start(void){
    if(s_can==NULL) return CAN_ERR_NOT_INITIALISED ;
    s_can->MCR &= (0xfffffffe) ;
    status st = can_wait_flag(&s_can->MSR,                  // which register to watch  
                                CAN_MSR_INAK,               // which bit to watch       
                                false,                      // wait until it becomes 0  
                                CAN_WAIT_TIMEOUT_ITER);

    return st; 
}

status can_filter_accept_all(uint8_t fifo)
{
    if (fifo > 1U)
        return INVALID_PARAM;

    if (s_can == NULL)
        return CAN_ERR_NOT_INITIALISED;

    // Enter filter initialization mode
    s_can->FMR |= (1U << 0U);

    // Assign filter banks 0–13 to CAN1
    s_can->FMR = (s_can->FMR & ~(0x3FU << 8U)) |
                 (14U << 8U) |
                 (1U << 0U);

    // Deactivate filter bank 0 before configuration
    s_can->FA1R &= ~(1U << 0U);

    // Configure 32-bit scale
    s_can->FS1R |= (1U << 0U);

    // Configure identifier mask mode
    s_can->FM1R &= ~(1U << 0U);

    // Select FIFO
    if (fifo == 1U)
        s_can->FFA1R |= (1U << 0U);
    else
        s_can->FFA1R &= ~(1U << 0U);

    // Accept all standard and extended identifiers
    s_can->sFilterRegister[0].FR1 = 0U;
    s_can->sFilterRegister[0].FR2 = 0U;

    // Activate filter bank 0
    s_can->FA1R |= (1U << 0U);

    // Leave filter initialization mode
    s_can->FMR &= ~(1U << 0U);

    return OK;
}

status can_transmit(const frame_t *frame){
    if(s_can==NULL) return CAN_ERR_NOT_INITIALISED ;
    if(frame==NULL) return INVALID_PARAM ;
    if(frame->len > 8) return INVALID_LEN ;
    

    for(int mb=0 ; mb<3 ; mb++){
        if(s_can->TSR & (1U<<(26+mb))){
            if(frame->extended) s_can->sTxMailBox[mb].TIR = (frame->ID << 3) | (1U<<2) ;
            else s_can->sTxMailBox[mb].TIR = (frame->ID << 21) ;

            if(frame->remote) s_can->sTxMailBox[mb].TIR |= (2U) ;
            
            s_can->sTxMailBox[mb].TDTR = frame->len ;
            uint8_t j = 0 ;
            s_can->sTxMailBox[mb].TDLR = 0 ;
            s_can->sTxMailBox[mb].TDHR = 0 ;
            for(uint8_t i=0 ; i<(frame->len) ; i++){
                if(i<=3){
                    s_can->sTxMailBox[mb].TDLR |=  (uint32_t)((frame->data[i])  << (8*i)) ;
                } 
                else{ 
                    s_can->sTxMailBox[mb].TDHR |= (uint32_t)((frame->data[i])  << (8*j)) ;
                    j++ ;
                }        
            }
            s_can->sTxMailBox[mb].TIR |= 1U ;  
            return OK ; 
        }
        
    }
    return CAN_ERR_NO_FREE_MAILBOX ;
}

uint8_t can_rx_pending(uint8_t fifo){
    if (s_can == NULL) return 0U;

    if (fifo == 0U) {
        return (uint8_t)(s_can->RF0R & CAN_RF0R_FMP0);    // low 2 bits: 0..3 
    } else if (fifo == 1U) {
        return (uint8_t)(s_can->RF1R & CAN_RF1R_FMP1);
    }
    return 0U;                                            // invalid fifo number 
}

uint8_t can_tx_free_mailboxes(void){
    if (s_can == NULL) return 0U;

    uint32_t tsr  = s_can->TSR;                           // read once 
    uint8_t  free = 0U;

    if (tsr & CAN_TSR_TME0) free++;
    if (tsr & CAN_TSR_TME1) free++;
    if (tsr & CAN_TSR_TME2) free++;

    return free;                                          // 0..3 
}

status can_receive(uint8_t fifo, frame_t *out){
    if(s_can==NULL) return CAN_ERR_NOT_INITIALISED ;
    if(out==NULL || fifo >1) return INVALID_PARAM ;
    
    if(!can_rx_pending(fifo)) return CAN_ERR_FIFO_EMPTY ;

    if(s_can->sFIFOMailBox[fifo].RIR & (4U)){
        out->extended = true ;
        out->ID = (s_can->sFIFOMailBox[fifo].RIR) >> 3 ;
    } 
    else{
        out->extended = false ;
        out->ID = (s_can->sFIFOMailBox[fifo].RIR) >> 21 ;
    } 

    out->remote = ((s_can->sFIFOMailBox[fifo].RIR& 2U) != 0U) ; 


    out->len = (s_can->sFIFOMailBox[fifo].RDTR) & (0xF) ;
    if(out->len > 8 ) out->len = 8 ;

    out->FIFO_number = fifo ;
    out->matched_fil_idx = (s_can->sFIFOMailBox[fifo].RDTR  >> 8) & 0xFF ;
    out->can_timestamp =
    (uint16_t)(s_can->sFIFOMailBox[fifo].RDTR >> 16);

    for(uint8_t i=0 ; i<8 ; i++){
        out->data[i] = 0 ;
    }
    uint8_t j = 0 ;
    for(uint8_t i=0 ; i<(out->len) ; i++){
        if(i<=3){
            out->data[i] =  (s_can->sFIFOMailBox[fifo].RDLR >> (8*i)) & 0xFF ;
        }
        else {
            out->data[i] =  (s_can->sFIFOMailBox[fifo].RDHR >> (8*j)) & 0xFF ; 
            j++ ; 
        }
    }

    if (fifo == 0U) {
        s_can->RF0R = CAN_RF0R_RFOM0 ;
    } else {
        s_can->RF1R = CAN_RF1R_RFOM1 ;
    }

    return OK ;
}


status can_rx_interrupt_enable(uint8_t priority)
{
    if (s_can == NULL)
        return CAN_ERR_NOT_INITIALISED;

    
    // Clear any stale overrun condition
    // FOVR0 is write-one-to-clear
    s_can->RF0R = CAN_RF0R_FOVR0;

    // Enable FIFO0 message-pending interrupt
    s_can->IER |= CAN_IER_FMPIE0;

    // Configure NVIC
    NVIC_DisableIRQ(CAN1_RX0_IRQn);
    NVIC_ClearPendingIRQ(CAN1_RX0_IRQn);
    NVIC_SetPriority(CAN1_RX0_IRQn, priority);
    NVIC_EnableIRQ(CAN1_RX0_IRQn);

    return OK;
}


void can_rx_interrupt_disable(void)
{
    if (s_can == NULL)
        return;

    s_can->IER &= ~CAN_IER_FMPIE0;

    NVIC_DisableIRQ(CAN1_RX0_IRQn);
    NVIC_ClearPendingIRQ(CAN1_RX0_IRQn);
}


void can_get_rx_stats(can_rx_stats_t *stats)
{
    if (stats == NULL)
        return;

    stats->rx_frames =
        s_rx_stats.rx_frames;

    stats->queued_frames =
        s_rx_stats.queued_frames;

    stats->dropped_frames =
        s_rx_stats.dropped_frames;

    stats->fifo_overruns =
        s_rx_stats.fifo_overruns;
}


bool can_rx_pop(frame_t *frame)
{
    return RingBuffer_Pop(&s_rx_buffer, frame);
}



void CAN1_RX0_IRQHandler(void)
{
    if (s_can == NULL)
        return;

    /* Drain all pending messages from hardware FIFO0 */
    while (can_rx_pending(0U) > 0U)
    {
        frame_t received_frame;

        /* Extract one frame and release hardware FIFO entry */
        if (can_receive(0U, &received_frame) != OK)
            break;

        /* Capture a separate timestamp for each received frame */
        received_frame.time_stamps = timestamp_us();

        s_rx_stats.rx_frames++;

        /* Push complete frame into software ring buffer */
        if (RingBuffer_Push(&s_rx_buffer, &received_frame))
        {
            s_rx_stats.queued_frames++;
        }
        else
        {
            s_rx_stats.dropped_frames++;
        }
    }

    /* Check hardware FIFO0 overrun */
    if (s_can->RF0R & CAN_RF0R_FOVR0)
    {
        s_rx_stats.fifo_overruns++;

        /* FOVR0 is cleared by writing 1 */
        s_can->RF0R = CAN_RF0R_FOVR0;
    }
}


status can_get_error_status(can_error_status_t *out)
{
    if (s_can == NULL)
        return CAN_ERR_NOT_INITIALISED;

    if (out == NULL)
        return INVALID_PARAM;

    // Read ESR once to obtain a consistent snapshot.
    uint32_t esr = s_can->ESR;

    out->raw_esr = esr;

    // Error counters
    out->transmit_error_count = (uint8_t)((esr >> 16U) & 0xFFU);
    out->receive_error_count  = (uint8_t)((esr >> 8U) & 0xFFU);

    // Last Error Code
    out->last_error_code = (uint8_t)((esr >> 4U) & 0x07U);

    // Error status flags
    out->error_warning = ((esr & (1U << 0U)) != 0U);
    out->error_passive  = ((esr & (1U << 1U)) != 0U);
    out->bus_off        = ((esr & (1U << 2U)) != 0U);

    return OK;
}

status can_recover_from_bus_off(void)
{
    status st;
    uint32_t esr;

    // 1. Check peripheral initialisation
    if (s_can == NULL)
    {
        return CAN_ERR_NOT_INITIALISED;
    }

    // 2. Manual recovery is only allowed when ABOM = 0
    if (s_auto_bus_off_recovery)
    {
        return CAN_ERR_AUTO_RECOVERY_ENABLED;
    }

    // 3. Check whether controller is actually bus-off
    esr = s_can->ESR;

    if ((esr & CAN_ESR_BOFF) == 0U)
    {
        return CAN_ERR_NOT_BUS_OFF;
    }

    // 4. Request initialization mode
    s_can->MCR |= CAN_MCR_INRQ;

    st = can_wait_flag(
        &s_can->MSR,
        CAN_MSR_INAK,
        true,
        CAN_WAIT_TIMEOUT_ITER
    );

    if (st != OK)
    {
        return st;
    }

    // 5. Request normal operation
    s_can->MCR &= ~CAN_MCR_INRQ;

    st = can_wait_flag(
        &s_can->MSR,
        CAN_MSR_INAK,
        false,
        CAN_WAIT_TIMEOUT_ITER
    );

    if (st != OK)
    {
        return st;
    }

    // 6. Recovery sequence is now handled by hardware.
    // Do not wait here for BOFF to clear.

    return OK;
}


/* Encode a CAN identifier into bxCAN's 32-bit filter format. */
static uint32_t can_filter_encode_32(uint32_t id, bool extended)
{
    if (extended)
    {
        return ((id & 0x1FFFFFFFU) << 3U) |
               CAN_FILTER_IDE_BIT;
    }

    return (id & 0x7FFU) << 21U;
}


/*
 * Encode a CAN identifier into bxCAN's 16-bit filter format.
 *
 * Standard:
 *   STID[10:0] -> bits 15:5
 *
 * Extended:
 *   ID[28:18]  -> bits 15:5
 *   ID[17:15]  -> bits 2:0
 *   IDE        -> bit 3
 *
 * NOTE: 16-bit extended filters can only compare 14 identifier bits.
 */
static uint16_t can_filter_encode_16(uint32_t id, bool extended)
{
    if (extended)
    {
        return (uint16_t)(
            (((id >> 18U) & 0x7FFU) << 5U) |
            ((id >> 15U) & 0x07U) |
            (1U << 3U)
        );
    }

    return (uint16_t)((id & 0x7FFU) << 5U);
}


/* Encode a mask using the same identifier layout. */
static uint32_t can_filter_encode_mask_32(
    uint32_t mask,
    bool extended)
{
    uint32_t encoded;

    if (extended)
    {
        encoded = ((mask & 0x1FFFFFFFU) << 3U);
    }
    else
    {
        encoded = ((mask & 0x7FFU) << 21U);
    }

    /* Always compare IDE so standard and extended frames differ. */
    encoded |= CAN_FILTER_IDE_BIT;

    return encoded;
}


/* 16-bit mask encoding. */
static uint16_t can_filter_encode_mask_16(
    uint32_t mask,
    bool extended)
{
    uint16_t encoded;

    if (extended)
    {
        encoded = (uint16_t)(
            (((mask >> 18U) & 0x7FFU) << 5U) |
            ((mask >> 15U) & 0x07U)
        );
    }
    else
    {
        encoded = (uint16_t)((mask & 0x7FFU) << 5U);
    }

    /* Compare IDE. */
    encoded |= (1U << 3U);

    return encoded;
}


status can_filter_config(const can_filter_config_t *cfg)
{
    uint32_t bank_mask;

    if (s_can == NULL)
        return CAN_ERR_NOT_INITIALISED;

    if (cfg == NULL)
        return INVALID_PARAM;

    if ((cfg->bank >= CAN_FILTER_BANK_COUNT) ||
        (cfg->fifo > 1U))
        return INVALID_PARAM;

    if ((cfg->mode != CAN_FILTER_MASK) &&
        (cfg->mode != CAN_FILTER_LIST))
        return INVALID_PARAM;

    if ((cfg->scale != CAN_FILTER_SCALE_16) &&
        (cfg->scale != CAN_FILTER_SCALE_32))
        return INVALID_PARAM;

    /* Validate identifiers according to frame format. */
    if (cfg->extended)
    {
        if ((cfg->id1 > 0x1FFFFFFFU) ||
            (cfg->id2 > 0x1FFFFFFFU))
            return INVALID_PARAM;
    }
    else
    {
        if ((cfg->id1 > 0x7FFU) ||
            (cfg->id2 > 0x7FFU))
            return INVALID_PARAM;
    }

    bank_mask = (1U << cfg->bank);

    /*
     * Enter filter initialization mode.
     * Preserve the existing CAN1/CAN2 bank split.
     */
    s_can->FMR |= CAN_FILTER_FINIT;

    /* Disable the bank before modifying its registers. */
    s_can->FA1R &= ~bank_mask;

    /* Configure filter scale. */
    if (cfg->scale == CAN_FILTER_SCALE_32)
        s_can->FS1R |= bank_mask;
    else
        s_can->FS1R &= ~bank_mask;

    /* Configure mask/list mode. */
    if (cfg->mode == CAN_FILTER_LIST)
        s_can->FM1R |= bank_mask;
    else
        s_can->FM1R &= ~bank_mask;

    /* Configure FIFO assignment. */
    if (cfg->fifo == 1U)
        s_can->FFA1R |= bank_mask;
    else
        s_can->FFA1R &= ~bank_mask;


    if (cfg->scale == CAN_FILTER_SCALE_32)
    {
        uint32_t filter_id1;
        uint32_t filter_id2;

        filter_id1 = can_filter_encode_32(
            cfg->id1,
            cfg->extended
        );

        if (cfg->mode == CAN_FILTER_MASK)
        {
            filter_id2 = can_filter_encode_mask_32(
                cfg->id2,
                cfg->extended
            );
        }
        else
        {
            filter_id2 = can_filter_encode_32(
                cfg->id2,
                cfg->extended
            );
        }

        s_can->sFilterRegister[cfg->bank].FR1 = filter_id1;
        s_can->sFilterRegister[cfg->bank].FR2 = filter_id2;
    }
    else
    {
        uint16_t id1;
        uint16_t id2;

        id1 = can_filter_encode_16(
            cfg->id1,
            cfg->extended
        );

        if (cfg->mode == CAN_FILTER_MASK)
        {
            uint16_t mask = can_filter_encode_mask_16(
                cfg->id2,
                cfg->extended
            );

            /*
             * Two 16-bit identifier/mask pairs.
             * Duplicate the pair to make both slots equivalent.
             */
            s_can->sFilterRegister[cfg->bank].FR1 =
                ((uint32_t)mask << 16U) | id1;

            s_can->sFilterRegister[cfg->bank].FR2 =
                ((uint32_t)mask << 16U) | id1;
        }
        else
        {
            id2 = can_filter_encode_16(
                cfg->id2,
                cfg->extended
            );

            /*
             * Four 16-bit list entries.
             * Duplicate the two requested IDs.
             */
            s_can->sFilterRegister[cfg->bank].FR1 =
                ((uint32_t)id2 << 16U) | id1;

            s_can->sFilterRegister[cfg->bank].FR2 =
                ((uint32_t)id2 << 16U) | id1;
        }
    }

    /* Activate only if requested. */
    if (cfg->enable)
        s_can->FA1R |= bank_mask;

    /* Leave filter initialization mode. */
    s_can->FMR &= ~CAN_FILTER_FINIT;

    return OK;
}












