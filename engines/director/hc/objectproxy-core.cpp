#include "object.h"


MCObjectProxyBase::MCObjectProxyBase(MCObject *p_object) :
  m_object(p_object),
  m_refcount(1)		// The pointed-to object holds a reference
{
}

MCObjectProxyBase::~MCObjectProxyBase()
{
    // Shouldn't get deleted if there are references outstanding!
    MCAssert(m_refcount == 0);
}

MCObject* MCObjectProxyBase::Get()
{
    MCAssert(m_object != nil);
    return m_object;
}

void MCObjectProxyBase::Clear()
{
    if (m_object)
    {
	// The object is being deleted so it can no longer be reached
	m_object = nil;

	// Release the reference the object holds to this proxy
	Release();
    }
}

void MCObjectProxyBase::Retain()
{
    m_refcount += 1;
}

void MCObjectProxyBase::Release()
{
    // Sanity check to prevent over-releases (which implies a bug in the Handle
    // RAII class) as there shouldn't be another way to get a reference.
    MCAssert(m_refcount > 0);

    if (--m_refcount <= 0)
    {
        delete this;
    }
}

bool MCObjectProxyBase::ObjectExists() const
{
    return m_object != NULL;
}
