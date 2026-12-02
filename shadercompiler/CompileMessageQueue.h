// Copyright © 2011 CCP ehf.

#pragma once
#ifndef CompileMessageQueue_H
#define CompileMessageQueue_H

// --------------------------------------------------------------------------------------
// Description:
//   Maintains a queue of output compile error/warning messages and outputs unique messages
//   to stdout. Uses a separate thread for outputting messages.
// --------------------------------------------------------------------------------------
class CompileMessageQueue
{
public:
	CompileMessageQueue();
	~CompileMessageQueue();

#if _WIN32
	void AddMessages( ID3DBlob* buffer );
	void AddMessages( IDxcBlobEncoding* buffer ); // windows only? or is it also for mac
#endif
	void AddMessage( const char* format, ... );

	void Flush();
	void SetEntryFileName( const char* fileName );

	const char* GetEntryFileName() const;

private:
	void Run();
	void OutputMessages( const char* messages, size_t length );

	// Message queue. m_messages and m_stop are guarded by m_messagesMutex.
	std::queue<std::string> m_messages;
	std::mutex m_messagesMutex;
	// Signalled when messages are added or a stop is requested
	std::condition_variable m_queueEvent;
	std::thread m_thread;

	// A set of already printed messages
	std::set<std::string> m_printedMessages;
	// Entry point file name (for fixing compiler messages)
	std::string m_entryFileName;
	// Flag to stop the message processing thread
	bool m_stop = false;
};

#endif // CompileMessageQueue_H
