// Copyright © 2026 CCP ehf.

#pragma once
#ifndef Tr2BackgroundWorker_h
#define Tr2BackgroundWorker_h

#include <IBlueCallbackMan.h>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>

// --------------------------------------------------------------------------------------
// Description:
//   Tr2BackgroundWorker is a small class to offer asynchronous execution of tasks.
// See Also:
//   Tr2ProceduralGeometryProvider, Tr2BackgroundJob
// --------------------------------------------------------------------------------------
class Tr2BackgroundWorker
{
public:
	static IBlueCallbackMan& Instance();
};

/**
 * @brief Work queued on Tr2BackgroundWorker that the thread that started it can also wait for, or take over: when that
 * thread needs the result before the worker has started the work, it runs the work itself instead of waiting behind
 * the worker's other jobs. The work runs exactly once, on whichever thread takes it first. Whoever holds the job can
 * let go of it at any time; the worker holds it until it has run.
 */
class Tr2BackgroundJob
{
public:
	/**
	 * @brief Queues work on the worker.
	 * @param synchronous Run it here, at once, instead (tests and tools); also done when the worker refuses it.
	 */
	static std::shared_ptr<Tr2BackgroundJob> Start( std::function<void()> work, bool synchronous );

	explicit Tr2BackgroundJob( std::function<void()> work );

	/**
	 * @brief Whether the work has finished; safe from any thread.
	 */
	bool IsDone() const;

	/**
	 * @brief Returns once the work has finished: runs it here if no thread has taken it yet, otherwise waits for the one
	 * that did.
	 */
	void RunOrWait();

private:
	static void RunQueued( void* context );

	/**
	 * @brief Runs the work on this thread if no thread has taken it yet; returns whether it did.
	 */
	bool RunIfUnclaimed();

	std::function<void()> m_work;
	std::atomic<bool> m_claimed{ false };
	// Read without the lock by IsDone; written under it, so that waiters can't miss the notification
	std::atomic<bool> m_done{ false };
	std::mutex m_mutex;
	std::condition_variable m_finished;
};

#endif // Tr2BackgroundWorker_h
