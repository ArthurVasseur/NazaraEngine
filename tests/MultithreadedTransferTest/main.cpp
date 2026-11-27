#include <Nazara/Core.hpp>
#include <Nazara/Core/TaskScheduler.hpp>
#include <Nazara/Core/ThreadLocalData.hpp>
#include <Nazara/Renderer.hpp>
#include <atomic>
#include <chrono>
#include <iostream>
#include <mutex>
#include <span>
#include <charconv>
#include <optional>
#include <string_view>
#include <vector>

NAZARA_REQUEST_DEDICATED_GPU()

namespace
{
	constexpr Nz::UInt64 BufferSize = 4 * 1024;
	constexpr std::size_t BufferCountPerIteration = 64;
	constexpr std::size_t FramebufferCount = 16;
	constexpr Nz::UInt32 FramebufferSize = 64;
	constexpr unsigned int IterationCount = 32;

	struct ProducedBuffer
	{
		std::shared_ptr<Nz::GpuBuffer> buffer;
		Nz::UInt32 pattern;
	};
}

int main(int argc, char* argv[])
{
	Nz::Application<Nz::Renderer> app(argc, argv);

	std::shared_ptr<Nz::GpuDevice> device = Nz::Renderer::Instance()->InstanciateGpuDevice(0);
	const Nz::GpuDeviceInfo& deviceInfo = device->GetDeviceInfo();

	bool singleThreaded = app.GetCommandLineParameters().HasFlag("single-thread");

	unsigned int workerCount = 0;
	if (std::string_view workerCountStr; app.GetCommandLineParameters().GetParameter("workers", &workerCountStr))
		std::from_chars(workerCountStr.data(), workerCountStr.data() + workerCountStr.size(), workerCount);

	std::optional<Nz::TaskScheduler> taskScheduler;
	taskScheduler.emplace(workerCount);

	auto Schedule = [&](Nz::TaskScheduler::Task&& task)
	{
		if (singleThreaded)
			task();
		else
			taskScheduler->AddTask(std::move(task));
	};

	std::cout << "device: " << deviceInfo.name << std::endl;
	std::cout << "multiThreading feature: " << (deviceInfo.features.multiThreading ? "true" : "false") << std::endl;
	std::cout << "workers: " << (singleThreaded ? 0 : taskScheduler->GetWorkerCount()) << std::endl;

	Nz::ThreadLocalData<std::unique_ptr<Nz::GpuAsyncCommands>> threadCommands;

	std::mutex mutex;
	std::vector<ProducedBuffer> producedBuffers;

	std::size_t bufferCount = 0;
	std::atomic_size_t mismatchCount = 0;
	std::atomic_bool mapFailed = false;

	auto startTime = std::chrono::steady_clock::now();

	for (unsigned int iteration = 0; iteration < IterationCount; ++iteration)
	{
		for (std::size_t bufferIndex = 0; bufferIndex < BufferCountPerIteration; ++bufferIndex)
		{
			Nz::UInt32 pattern = Nz::UInt32(iteration) << 16 | Nz::UInt32(bufferIndex);

			Schedule([&, pattern]
			{
				std::unique_ptr<Nz::GpuAsyncCommands>& asyncCommands = threadCommands.GetOrCreate();
				if (!asyncCommands)
					asyncCommands = device->InstantiateAsyncCommands(Nz::QueueType::Transfer);

				std::vector<Nz::UInt32> content(BufferSize / sizeof(Nz::UInt32), pattern);

				std::shared_ptr<Nz::GpuBuffer> buffer = device->InstantiateBuffer(BufferSize, Nz::BufferUsage::MemoryMapping | Nz::BufferUsage::StorageBuffer | Nz::BufferUsage::TransferDestination);
				buffer->Fill(*asyncCommands, content.data(), 0, BufferSize);

				std::lock_guard lock(mutex);
				producedBuffers.push_back({ std::move(buffer), pattern });
			});
		}

		taskScheduler->WaitForTasks();

		std::vector<std::unique_ptr<Nz::GpuAsyncCommands>> pendingCommands;
		threadCommands.Iterate([&](std::thread::id /*threadId*/, std::unique_ptr<Nz::GpuAsyncCommands>& asyncCommands)
		{
			if (asyncCommands)
				pendingCommands.push_back(std::move(asyncCommands));
		});

		if (!pendingCommands.empty())
			device->SubmitAsyncCommands(std::span(pendingCommands), true);

		// Half on the main thread, half on the workers, so several consumer contexts compete for the fences
		for (std::size_t bufferIndex = 0; bufferIndex < producedBuffers.size(); ++bufferIndex)
		{
			auto ReadBack = [&, bufferIndex, iteration]
			{
				const ProducedBuffer& producedBuffer = producedBuffers[bufferIndex];

				const Nz::UInt32* content = static_cast<const Nz::UInt32*>(producedBuffer.buffer->Map(0, Nz::Buffer::WholeSize));
				if (!content)
				{
					mapFailed = true;
					return;
				}

				for (std::size_t i = 0; i < BufferSize / sizeof(Nz::UInt32); ++i)
				{
					if (content[i] != producedBuffer.pattern)
					{
						std::lock_guard lock(mutex);
						std::cerr << "iteration " << iteration << ": expected " << producedBuffer.pattern << ", got " << content[i] << " at index " << i << std::endl;
						mismatchCount++;
						break;
					}
				}

				producedBuffer.buffer->Unmap();
			};

			if (bufferIndex % 2 == 0)
				ReadBack();
			else
				Schedule(ReadBack);
		}

		taskScheduler->WaitForTasks();

		if (mapFailed)
		{
			std::cerr << "failed to map buffer" << std::endl;
			return EXIT_FAILURE;
		}

		bufferCount += producedBuffers.size();

		for (std::size_t bufferIndex = 0; bufferIndex < producedBuffers.size(); bufferIndex += 2)
		{
			Schedule([buffer = std::move(producedBuffers[bufferIndex].buffer)]() mutable
			{
				buffer.reset();
			});
		}

		taskScheduler->WaitForTasks();
		producedBuffers.clear();
	}

	auto elapsedTime = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startTime);

	std::cout << bufferCount << " buffers created, filled and read back in " << elapsedTime.count() << "ms" << std::endl;
	std::cout << mismatchCount.load() << " mismatches" << std::endl;

	// A framebuffer owns one object per context, which only the thread owning that context can delete
	{
		std::vector<Nz::GpuRenderPass::Attachment> attachments = {
			{
				Nz::PixelFormat::RGBA8,
				Nz::AttachmentLoadOp::Clear,
				Nz::AttachmentLoadOp::Discard,
				Nz::AttachmentStoreOp::Store,
				Nz::AttachmentStoreOp::Discard,
				Nz::TextureLayout::Undefined,
				Nz::TextureLayout::ColorInput
			}
		};

		std::vector<Nz::GpuRenderPass::SubpassDescription> subpassDescriptions = {
			{ { Nz::GpuRenderPass::AttachmentReference{ 0, Nz::TextureLayout::ColorOutput } }, {}, {}, std::nullopt }
		};

		std::vector<Nz::GpuRenderPass::SubpassDependency> subpassDependencies = {
			{
				Nz::GpuRenderPass::ExternalSubpassIndex, Nz::PipelineStage::ColorOutput, {},
				0, Nz::PipelineStage::ColorOutput, Nz::MemoryAccess::ColorWrite,
				true
			}
		};

		std::shared_ptr<Nz::GpuRenderPass> renderPass = device->InstantiateRenderPass(std::move(attachments), std::move(subpassDescriptions), std::move(subpassDependencies));

		std::vector<std::shared_ptr<Nz::GpuFramebuffer>> framebuffers;

		for (std::size_t i = 0; i < FramebufferCount; ++i)
		{
			Schedule([&]
			{
				Nz::TextureInfo textureInfo;
				textureInfo.pixelFormat = Nz::PixelFormat::RGBA8;
				textureInfo.type = Nz::ImageType::E2D;
				textureInfo.usageFlags = Nz::TextureUsage::ColorAttachment | Nz::TextureUsage::ShaderSampling;
				textureInfo.levelCount = 1;
				textureInfo.width = FramebufferSize;
				textureInfo.height = FramebufferSize;

				std::shared_ptr<Nz::Texture> texture = device->InstantiateTexture(textureInfo);
				std::shared_ptr<Nz::GpuFramebuffer> framebuffer = device->InstantiateFramebuffer(FramebufferSize, FramebufferSize, renderPass, { std::move(texture) });

				std::lock_guard lock(mutex);
				framebuffers.push_back(std::move(framebuffer));
			});
		}

		taskScheduler->WaitForTasks();

		std::cout << framebuffers.size() << " framebuffers created on worker threads" << std::endl;
		framebuffers.clear();
		std::cout << "framebuffers released from the main thread" << std::endl;
	}

	std::cout << "releasing thread commands" << std::endl;
	threadCommands.Clear();

	std::cout << "releasing task scheduler" << std::endl;
	taskScheduler.reset();

	std::cout << "releasing device" << std::endl;
	device.reset();

	std::cout << "shutting down" << std::endl;

	return (mismatchCount == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
