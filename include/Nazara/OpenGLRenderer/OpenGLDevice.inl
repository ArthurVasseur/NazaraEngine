// Copyright (C) 2026 Jérôme "SirLynix" Leclercq (lynix680@gmail.com)
// This file is part of the "Nazara Engine - OpenGL renderer"
// For conditions of distribution and use, see copyright notice in Export.hpp

namespace Nz
{
	inline const GL::Context& OpenGLDevice::GetReferenceContext() const
	{
		return *m_referenceContext;
	}

	inline void OpenGLDevice::NotifyBufferDestruction(GLuint buffer) const
	{
		NotifyObjectDestruction(GL::SharedObjectType::Buffer, buffer);
	}

	inline void OpenGLDevice::NotifyProgramDestruction(GLuint program) const
	{
		NotifyObjectDestruction(GL::SharedObjectType::Program, program);
	}

	inline void OpenGLDevice::NotifySamplerDestruction(GLuint sampler) const
	{
		NotifyObjectDestruction(GL::SharedObjectType::Sampler, sampler);
	}

	inline void OpenGLDevice::NotifyTextureDestruction(GLuint texture) const
	{
		NotifyObjectDestruction(GL::SharedObjectType::Texture, texture);
	}

	inline void OpenGLDevice::NotifyContextDestruction(const GL::Context& context) const
	{
		std::lock_guard lock(m_contextMutex);
		m_contexts.erase(&context);
	}
}
