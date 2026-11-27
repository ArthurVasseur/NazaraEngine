#include <Nazara/Core.hpp>
#include <NazaraUtils/CallOnExit.hpp>
#include <Nazara/OpenGLRenderer/OpenGLDevice.hpp>
#include <Nazara/OpenGLRenderer/Wrapper.hpp>
#include <Nazara/Renderer.hpp>
#include <atomic>
#include <iostream>
#include <thread>
#include <vector>

NAZARA_REQUEST_DEDICATED_GPU()

namespace
{
	constexpr Nz::UInt64 LargeBufferSize = 16 * 1024 * 1024;
	constexpr Nz::UInt64 SmallBufferSize = 4 * 1024;
	constexpr Nz::UInt32 Pattern = 0x5A5AA5A5;

	std::size_t FenceWaitCount()
	{
#ifdef NAZARA_DEBUG
		return Nz::GL::Context::GetThreadFenceWaitCount();
#else
		return 0;
#endif
	}

	void WaitForStep(const std::atomic_uint& step, unsigned int expectedStep)
	{
		while (step.load(std::memory_order_acquire) != expectedStep)
			std::this_thread::yield();
	}
}

int main(int argc, char* argv[])
{
	Nz::Application<Nz::Renderer> app(argc, argv);

	std::shared_ptr<Nz::GpuDevice> device = Nz::Renderer::Instance()->InstanciateGpuDevice(0);
	if (!dynamic_cast<Nz::OpenGLDevice*>(device.get()))
	{
		std::cout << "not the OpenGL renderer, skipping" << std::endl;
		return EXIT_SUCCESS;
	}

	std::cout << "device: " << device->GetDeviceInfo().name << std::endl;

	constexpr Nz::BufferUsageFlags bufferUsage = Nz::BufferUsage::MemoryMapping | Nz::BufferUsage::StorageBuffer | Nz::BufferUsage::TransferDestination;

	std::shared_ptr<Nz::GpuBuffer> largeBuffer = device->InstantiateBuffer(LargeBufferSize, bufferUsage);
	std::shared_ptr<Nz::GpuBuffer> smallBuffer = device->InstantiateBuffer(SmallBufferSize, bufferUsage);

	std::atomic_uint step = 0;
	std::size_t firstConsumerWaits = 0;
	std::size_t secondConsumerWaits = 0;
	std::size_t mismatchCount = 0;

	std::thread producer([&]
	{
		std::vector<Nz::UInt32> content(LargeBufferSize / sizeof(Nz::UInt32), Pattern);
		largeBuffer->Fill(content.data(), 0, LargeBufferSize);
		smallBuffer->Fill(content.data(), 0, SmallBufferSize);

		step.store(1, std::memory_order_release);

		WaitForStep(step, 3);
	});

	std::thread firstConsumer([&]
	{
		WaitForStep(step, 1);

		if (smallBuffer->Map(0, Nz::Buffer::WholeSize))
			smallBuffer->Unmap();

		firstConsumerWaits = FenceWaitCount();
		step.store(2, std::memory_order_release);
	});

	std::thread secondConsumer([&]
	{
		WaitForStep(step, 2);
		Nz::CallOnExit releaseProducer([&] { step.store(3, std::memory_order_release); });

		const Nz::UInt32* content = static_cast<const Nz::UInt32*>(largeBuffer->Map(0, Nz::Buffer::WholeSize));
		secondConsumerWaits = FenceWaitCount();

		if (!content)
		{
			std::cerr << "failed to map the large buffer" << std::endl;
			mismatchCount = 1;
			return;
		}

		for (std::size_t i = 0; i < LargeBufferSize / sizeof(Nz::UInt32); ++i)
		{
			if (content[i] != Pattern)
			{
				std::cerr << "expected " << Pattern << ", got " << content[i] << " at index " << i << std::endl;
				mismatchCount++;
				break;
			}
		}

		largeBuffer->Unmap();
	});

	producer.join();
	firstConsumer.join();
	secondConsumer.join();

#ifdef NAZARA_DEBUG
	std::cout << "first consumer waited for " << firstConsumerWaits << " fence(s)" << std::endl;
	std::cout << "second consumer waited for " << secondConsumerWaits << " fence(s)" << std::endl;
#else
	std::cout << "fence waits are only counted in debug builds, skipping those checks" << std::endl;
#endif
	std::cout << mismatchCount << " mismatches" << std::endl;

	largeBuffer.reset();
	smallBuffer.reset();
	device.reset();

#ifdef NAZARA_DEBUG
	if (firstConsumerWaits == 0)
	{
		std::cerr << "the first consumer never waited, the producer upload wasn't published" << std::endl;
		return EXIT_FAILURE;
	}

	if (secondConsumerWaits == 0)
	{
		std::cerr << "the second consumer never waited, the first one consumed its fence" << std::endl;
		return EXIT_FAILURE;
	}
#endif

	return (mismatchCount == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
