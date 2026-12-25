#pragma once

// Stands in for Nordic's header, which QDec.h uses only to turn on the peripheral's debounce filter.
struct NRF_QDEC_Type
{
};

inline void nrf_qdec_dbfen_enable(NRF_QDEC_Type*)
{
}
