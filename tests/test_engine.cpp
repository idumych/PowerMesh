// Copyright 2026, the PowerMesh contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// End-to-end engine test against a mock MeshCore companion that speaks the
// real wire protocol over loopback TCP.  Exercises the connect handshake,
// contact and channel sync, the message-sync loop, and the send/ack path
// including retry and failure.

#include <arpa/inet.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Engine.h"
#include "MockDevice.h"

using namespace meshy;

static int g_failures = 0;
static int g_checks = 0;

static void Check(const std::string& name, const std::string& got, const std::string& want)
{
    g_checks++;
    if (got != want) {
        g_failures++;
        printf("FAIL %s\n  got  %s\n  want %s\n", name.c_str(), got.c_str(), want.c_str());
    }
}

static void CheckTrue(const std::string& name, bool cond)
{
    g_checks++;
    if (!cond) {
        g_failures++;
        printf("FAIL %s\n", name.c_str());
    }
}

static std::string Num(long long v)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%lld", v);
    return buf;
}

// ─── Listener that records what the UI would see ─────────────────

class Recorder : public EngineListener {
public:
    virtual void OnConnectionState(ConnectionState s)
    {
        std::lock_guard<std::mutex> g(fLock);
        fState = s;
        fCv.notify_all();
    }
    virtual void OnSyncProgress(const SyncProgress& p)
    {
        std::lock_guard<std::mutex> g(fLock);
        fSyncActive = p.active;
        fCv.notify_all();
    }
    virtual void OnContactsChanged()
    {
        std::lock_guard<std::mutex> g(fLock);
        fContactEvents++;
        fCv.notify_all();
    }
    virtual void OnChannelsChanged()
    {
        std::lock_guard<std::mutex> g(fLock);
        fChannelEvents++;
        fCv.notify_all();
    }
    virtual void OnMessage(const std::string& key, int64_t id)
    {
        std::lock_guard<std::mutex> g(fLock);
        fMessages.push_back(std::make_pair(key, id));
        fCv.notify_all();
    }
    virtual void OnMessageStatus(int64_t id, int status)
    {
        std::lock_guard<std::mutex> g(fLock);
        fStatuses[id] = status;
        fCv.notify_all();
    }
    virtual void OnChannelMessage(int idx, int64_t id)
    {
        std::lock_guard<std::mutex> g(fLock);
        fChannelMessages.push_back(std::make_pair(idx, id));
        fCv.notify_all();
    }
    virtual void OnDeviceInfoChanged(const DeviceInfo& info)
    {
        std::lock_guard<std::mutex> g(fLock);
        fDevice = info;
        fCv.notify_all();
    }

    template <typename Pred>
    bool WaitFor(Pred p, int timeout_ms = 5000)
    {
        std::unique_lock<std::mutex> g(fLock);
        return fCv.wait_for(g, std::chrono::milliseconds(timeout_ms), p);
    }

    std::mutex fLock;
    std::condition_variable fCv;
    ConnectionState fState = CONN_DISCONNECTED;
    bool fSyncActive = false;
    int fContactEvents = 0;
    int fChannelEvents = 0;
    std::vector<std::pair<std::string, int64_t> > fMessages;
    std::vector<std::pair<int, int64_t> > fChannelMessages;
    std::map<int64_t, int> fStatuses;
    DeviceInfo fDevice;
};

static ByteBuffer IncomingDm(const std::string& key_hex, const std::string& text)
{
    ByteWriter w;
    w.U8(RESP_CODE_CONTACT_MSG_RECV_V3);
    w.U8(static_cast<uint8_t>(-20));  // SNR
    w.U16(0);
    w.Bytes(FromHexOrEmpty(key_hex.substr(0, 12)));  // 6-byte prefix
    w.U8(EncodePathLen(1, 1));
    w.U8(TXT_TYPE_PLAIN);
    w.U32(1700000500u);
    w.StrNul(text);
    return w.Take();
}

static ByteBuffer IncomingChannelMsg(uint8_t idx, const std::string& body)
{
    ByteWriter w;
    w.U8(RESP_CODE_CHANNEL_MSG_RECV_V3);
    w.U8(static_cast<uint8_t>(-18));
    w.U16(0);
    w.U8(idx);
    w.U8(EncodePathLen(2, 1));
    w.U8(TXT_TYPE_PLAIN);
    w.U32(1700000600u);
    w.StrNul(body);
    return w.Take();
}

int main()
{
    const char* db = "/tmp/meshy_engine_test.db";
    remove(db);

    MockDevice device;
    if (!device.Start()) {
        printf("FAIL mock device did not start\n");
        return 1;
    }

    // Queue two incoming messages for the sync loop to drain.
    device.Push(IncomingDm("aa00000000000000000000000000000000000000000000000000000000000001",
        "hello from alice"));
    device.Push(IncomingChannelMsg(0, "alice: hi channel"));

    Engine engine;
    Recorder rec;
    engine.SetListener(&rec);
    CheckTrue("engine start", engine.Start(db));

    char target[64];
    snprintf(target, sizeof(target), "127.0.0.1:%d", device.Port());
    engine.Connect(TRANSPORT_TCP, target);

    CheckTrue("connected", rec.WaitFor([&] { return rec.fState == CONN_CONNECTED; }));

    // The full handshake should land: self info, device info, contacts,
    // channels, then the message queue drains and sync finishes.
    CheckTrue("device info", rec.WaitFor([&] { return !rec.fDevice.model.empty(); }));
    Check("model", rec.fDevice.model, "MockRadio");
    Check("device name", rec.fDevice.name, "mocknode");
    Check("fw", Num(rec.fDevice.fw_ver), "10");

    CheckTrue("contacts synced", rec.WaitFor([&] { return rec.fContactEvents > 0; }));
    std::vector<Contact> contacts = engine.Store().GetContacts();
    Check("contact count", Num(static_cast<long long>(contacts.size())), "2");

    CheckTrue("channels synced", rec.WaitFor([&] { return rec.fChannelEvents > 0; }));
    std::vector<Channel> channels = engine.Store().GetChannels();
    // Slot 1 is empty on the mock, so only the named channel is stored.
    Check("channel count", Num(static_cast<long long>(channels.size())), "1");
    Check("channel name", channels[0].name, "general");

    // Queued messages arrive through the sync loop.
    CheckTrue("incoming dm", rec.WaitFor([&] { return rec.fMessages.size() >= 1; }));
    CheckTrue("incoming channel msg", rec.WaitFor([&] { return rec.fChannelMessages.size() >= 1; }));
    CheckTrue("sync finished", rec.WaitFor([&] { return !rec.fSyncActive; }));

    std::string alice = "aa00000000000000000000000000000000000000000000000000000000000001";
    std::vector<Message> msgs = engine.Store().GetMessages(alice);
    Check("stored dm count", Num(static_cast<long long>(msgs.size())), "1");
    Check("stored dm text", msgs[0].text, "hello from alice");
    Check("dm unread", Num(engine.Store().UnreadCount(alice)), "1");

    std::vector<ChannelMessage> cms = engine.Store().GetChannelMessages(0);
    Check("stored channel msg", Num(static_cast<long long>(cms.size())), "1");
    Check("channel sender", cms[0].sender_name, "alice");
    Check("channel body", cms[0].text, "hi channel");

    // ── Outgoing message: pending -> sent -> delivered ──
    size_t before = rec.fMessages.size();
    engine.SendMessage(alice, "hello back");
    CheckTrue("outgoing stored", rec.WaitFor([&] { return rec.fMessages.size() > before; }));
    int64_t out_id = rec.fMessages.back().second;
    CheckTrue("delivered", rec.WaitFor([&] {
        return rec.fStatuses.count(out_id) && rec.fStatuses[out_id] == MSG_DELIVERED;
    }));

    msgs = engine.Store().GetMessages(alice);
    Check("dm count after send", Num(static_cast<long long>(msgs.size())), "2");
    Check("outgoing text", msgs[1].text, "hello back");
    CheckTrue("outgoing is outgoing", msgs[1].is_outgoing);
    Check("outgoing status", Num(msgs[1].status), Num(MSG_DELIVERED));

    // A successful send records the route that worked.
    std::vector<PathHistoryEntry> hist = engine.Store().GetPathHistory(alice);
    CheckTrue("path recorded", hist.size() == 1 && hist[0].success_count == 1);

    // ── Channel send ──
    engine.SendChannelMessage(0, "from haiku");
    CheckTrue("channel sent", rec.WaitFor([&] { return rec.fChannelMessages.size() >= 2; }));
    cms = engine.Store().GetChannelMessages(0);
    Check("channel msgs after send", Num(static_cast<long long>(cms.size())), "2");
    CheckTrue("channel outgoing", cms[1].is_outgoing);

    // ── Two sends in flight: each ack lands on its own message ──
    size_t pair_before = rec.fMessages.size();
    engine.SendMessage(alice, "first, acked");
    engine.SendMessage(alice, "second, noack");
    CheckTrue("pair stored", rec.WaitFor([&] { return rec.fMessages.size() >= pair_before + 2; }));
    int64_t first_id = rec.fMessages[pair_before].second;
    int64_t second_id = rec.fMessages[pair_before + 1].second;
    CheckTrue("first delivered", rec.WaitFor([&] {
        return rec.fStatuses.count(first_id) && rec.fStatuses[first_id] == MSG_DELIVERED;
    }));
    CheckTrue("second not delivered",
        !(rec.fStatuses.count(second_id) && rec.fStatuses[second_id] == MSG_DELIVERED));
    CheckTrue("second eventually failed", rec.WaitFor(
        [&] {
            return rec.fStatuses.count(second_id) && rec.fStatuses[second_id] == MSG_FAILED;
        },
        40000));

    // ── Unacked send must retry, then fail ──
    device.SetAckOutgoing(false);
    int sent_before = device.SentCount();
    size_t msgs_before = rec.fMessages.size();
    engine.SendMessage(alice, "no ack expected");
    CheckTrue("second outgoing stored",
        rec.WaitFor([&] { return rec.fMessages.size() > msgs_before; }));
    int64_t fail_id = rec.fMessages.back().second;
    CheckTrue("eventually failed", rec.WaitFor(
        [&] {
            return rec.fStatuses.count(fail_id) && rec.fStatuses[fail_id] == MSG_FAILED;
        },
        40000));
    CheckTrue("retried before failing", device.SentCount() >= sent_before + 2);

    // ── Disconnect mid-send fails the message instead of leaving it pending ──
    size_t cut_before = rec.fMessages.size();
    engine.SendMessage(alice, "cut off");
    CheckTrue("cut-off stored", rec.WaitFor([&] { return rec.fMessages.size() > cut_before; }));
    int64_t cut_id = rec.fMessages.back().second;
    CheckTrue("cut-off sent", rec.WaitFor([&] {
        return rec.fStatuses.count(cut_id) && rec.fStatuses[cut_id] == MSG_SENT;
    }));
    engine.Disconnect();
    CheckTrue("disconnected", rec.WaitFor([&] { return rec.fState == CONN_DISCONNECTED; }));
    CheckTrue("cut-off failed", rec.WaitFor([&] {
        return rec.fStatuses.count(cut_id) && rec.fStatuses[cut_id] == MSG_FAILED;
    }));

    engine.SetListener(NULL);
    engine.Stop();
    device.Stop();

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
