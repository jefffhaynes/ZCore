#pragma once

#include <utility>
#include <zephyr/drivers/spi.h>
#include "Span.h"
#include "ErrorConverter.h"
#include "Pool.h"
#include "Task.h"

namespace ZCore
{

class SpiDevice 
{
public:
    static constexpr uint32_t MaxTransfers = 4;

    SpiDevice(const spi_dt_spec& spec) : _spec(spec)
    {
    }

    // A copy talks to the same device, but transfers in progress stay with the original.
    SpiDevice(const SpiDevice& other) : _spec(other._spec)
    {
    }

    bool IsReady()
    {
        return spi_is_ready_dt(&_spec);
    }

    ReturnCode Transfer(Span<const uint8_t> txBuffer, Span<uint8_t> rxBuffer)
    {
        struct spi_buf txBuf = {
            .buf = const_cast<uint8_t*>(txBuffer.GetData()),
            .len = txBuffer.GetLength()
        };

        struct spi_buf rxBuf = {
            .buf = rxBuffer.GetData(),
            .len = rxBuffer.GetLength()
        };

        struct spi_buf_set txBufSet = {
            .buffers = &txBuf,
            .count = 1
        };

        struct spi_buf_set rxBufSet = {
            .buffers = &rxBuf,
            .count = 1
        };

        auto err = spi_transceive_dt(&_spec, &txBufSet, &rxBufSet);
        return ErrorConverter::Convert(err);
    }

    // The buffers have to last until the transfer completes, even if the task is dropped. So does this device, and a
    // little longer, as the driver may still be returning from completing it when the task is awaited.
    Task TransferAsync(Span<const uint8_t> txBuffer, Span<uint8_t> rxBuffer)
    {
#if defined(CONFIG_SPI_ASYNC)
        // Zephyr would call it without looking.
        if(static_cast<const spi_driver_api*>(_spec.bus->api)->transceive_async == nullptr)
        {
            return ReturnCode::NotSupported;
        }

        TransferHandle handle;
        auto rc = _transfers.Acquire(handle);
        CHECK_RETURN_CODE(rc);

        auto& transfer = handle.Get();

        Task task;
        rc = _tcs.GetTask(task, transfer.State);
        CHECK_RETURN_CODE(rc);

        transfer.TxBuffer = 
        {
            .buf = const_cast<uint8_t*>(txBuffer.GetData()),
            .len = txBuffer.GetLength()
        };

        transfer.RxBuffer = 
        {
            .buf = rxBuffer.GetData(),
            .len = rxBuffer.GetLength()
        };

        transfer.TxBufferSet = 
        {
            .buffers = &transfer.TxBuffer,
            .count = 1
        };

        transfer.RxBufferSet = 
        {
            .buffers = &transfer.RxBuffer,
            .count = 1
        };

        // The transfer can complete before the call that starts it returns.
        transfer.Self = std::move(handle);

        auto err = spi_transceive_cb(_spec.bus, &_spec.config, &transfer.TxBufferSet, &transfer.RxBufferSet,
            OnTransferComplete, &transfer);

        // The driver doesn't call back about a transfer it didn't start.
        if(err < 0 && !task.IsComplete())
        {
            OnTransferComplete(_spec.bus, err, &transfer);
        }

        return task;
#else
        return ReturnCode::NotSupported;
#endif
    }

private:
    const struct spi_dt_spec _spec;

#if defined(CONFIG_SPI_ASYNC)
    struct PendingTransfer;
    using TransferHandle = PoolItemHandle<PendingTransfer>;

    // The driver reads the descriptors until the transfer completes, so they can't be on the caller's stack.
    struct PendingTransfer
    {
        struct spi_buf TxBuffer;
        struct spi_buf RxBuffer;
        struct spi_buf_set TxBufferSet;
        struct spi_buf_set RxBufferSet;
        TaskStateHandle State;

        // Keeps the transfer out of the pool until it completes.
        TransferHandle Self;
    };

    Pool<PendingTransfer, MaxTransfers> _transfers;
    TaskCompletionSource<MaxTransfers> _tcs;

    static void OnTransferComplete(const struct device *dev, int result, void *data)
    {
        auto transfer = static_cast<PendingTransfer*>(data);

        // Both are let go of on return, once the task is complete.
        auto self = std::move(transfer->Self);
        auto state = std::move(transfer->State);

        state.Get().SetComplete(ErrorConverter::Convert(result));
    }
#endif
};

}
