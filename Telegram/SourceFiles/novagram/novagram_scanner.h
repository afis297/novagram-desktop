/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include "mtproto/mtproto_proxy_data.h"
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QDateTime>
#include <vector>
#include <functional>

namespace Novagram::Scanner {

struct ScanStats {
	int totalProxies = 0;
	int userProxies = 0;
	int scannerProxies = 0;
	int deadScannerProxies = 0;
	int activeChecks = 0;
	bool isScanning = false;
	QString lastScanStatus;
};

// Auto-cleanup rule: prune scanner proxies dead for > 3 days (259200s).
// CRITICAL INVARIANT: proxies with source == 0 (User) MUST NEVER BE DELETED!
void PruneOldScannerProxies();

// Remove duplicate proxies by host:port, protecting user-created and active proxies.
int DeduplicateProxies();

// Scanner Engine
class Engine final {
public:
	static Engine &Instance();

	void startScan(
		std::function<void(const QString &log)> onLog,
		std::function<void(int aliveFound, int totalTested)> onDone);
	void stopScan();
	[[nodiscard]] bool isScanning() const;

	[[nodiscard]] QStringList sources() const;
	bool addSource(const QString &url);
	bool removeSource(const QString &url);

	[[nodiscard]] ScanStats stats() const;

private:
	Engine();
	~Engine();

	void loadSources();
	void saveSources();
	void fetchNextSource();
	void processSourceContent(const QString &content);
	void testCandidate(const MTP::ProxyData &proxy);

	QStringList _sources;
	bool _scanning = false;
	uint64 _scanGeneration = 0;
	std::vector<MTP::ProxyData> _candidates;
	int _currentCandidateIndex = 0;
	int _activeSockets = 0;
	int _aliveFound = 0;
	int _totalTested = 0;

	std::function<void(const QString &)> _onLog;
	std::function<void(int, int)> _onDone;
};

} // namespace Novagram::Scanner
