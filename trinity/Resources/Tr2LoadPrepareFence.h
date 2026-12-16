// Copyright © 2021 CCP ehf.

#pragma once

// Helper object that acts like a fence in load/prepare ResMan queues.
// It will put a fence into the background queue first and then when it's
// reached, into the main thread queue. This way we can track if all the
// resources that started loading before this fence is put, have finished
// loading and preparing.
// A new fence is reached and queues nothing until Put. The statistic
// Trinity/loadPrepareFenceCallbacksQueued counts the callbacks fences queue,
// Trinity/loadPrepareFencesReached the times a fence is reached through them.
class Tr2LoadPrepareFence
{
public:
	Tr2LoadPrepareFence();
	~Tr2LoadPrepareFence();

	//void Put();
	void Put( const std::function<void()>& onPrepared = std::function<void()>() );
	bool IsReached() const;
	void Cancel();

private:
	void QueueLoadFinished();
	static void StaticResourceLoadFinished( void* pContext );
	static void StaticResourcePrepFinished( void* pContext );

	CcpAtomic<uint32_t> m_resourceLoadCbId;
	CcpAtomic<uint32_t> m_resourcePrepCbId;
	std::function<void()> m_onPrepared;

	bool m_reached;
};
