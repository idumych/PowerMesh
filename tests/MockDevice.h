// Copyright 2026, the PowerMesh contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A mock MeshCore companion radio that speaks the real wire protocol over
// TCP. Used by test_engine.cpp and by fixture.cpp, the release tests' fake
// radio.

#ifndef POWERMESH_TESTS_MOCKDEVICE_H
#define POWERMESH_TESTS_MOCKDEVICE_H

#include <arpa/inet.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Engine.h"

namespace meshy {

// ─── Mock companion device ───────────────────────────────────────

class MockDevice {
public:
    MockDevice()
        : fListen(-1), fConn(-1), fPort(0), fRunning(false), fAckOutgoing(true), fSentCount(0),
          fLog(NULL)
    {
    }

    // any_address: listen on every interface (the release fixture, reached
    // from VMs); otherwise loopback only. port 0 picks a free one.
    bool Start(bool any_address = false, int port = 0)
    {
        fListen = socket(AF_INET, SOCK_STREAM, 0);
        if (fListen < 0)
            return false;
        int one = 1;
        setsockopt(fListen, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(any_address ? INADDR_ANY : INADDR_LOOPBACK);
        addr.sin_port = htons(static_cast<uint16_t>(port));
        if (bind(fListen, (struct sockaddr*)&addr, sizeof(addr)) != 0)
            return false;
        if (listen(fListen, 1) != 0)
            return false;
        socklen_t len = sizeof(addr);
        getsockname(fListen, (struct sockaddr*)&addr, &len);
        fPort = ntohs(addr.sin_port);
        fRunning = true;
        fThread = std::thread(&MockDevice::_Serve, this);
        return true;
    }

    void Stop()
    {
        fRunning = false;
        if (fConn >= 0) {
            shutdown(fConn, SHUT_RDWR);
            close(fConn);
            fConn = -1;
        }
        if (fListen >= 0) {
            shutdown(fListen, SHUT_RDWR);  // wakes a blocked accept()
            close(fListen);
            fListen = -1;
        }
        if (fThread.joinable())
            fThread.join();
    }

    int Port() const { return fPort; }
    void SetAckOutgoing(bool v) { fAckOutgoing = v; }
    void SetLog(FILE* f) { fLog = f; }
    int SentCount() const { return fSentCount.load(); }

    // Queues an unsolicited push (an incoming message, say).
    void Push(const ByteBuffer& payload)
    {
        std::lock_guard<std::mutex> g(fLock);
        fPushQueue.push_back(payload);
    }

    std::vector<uint8_t> ReceivedCommands()
    {
        std::lock_guard<std::mutex> g(fLock);
        return fCommands;
    }

private:
    void _Send(const ByteBuffer& payload)
    {
        if (fConn < 0)
            return;
        ByteBuffer f;
        f.push_back(RX_MARKER);
        f.push_back(static_cast<uint8_t>(payload.size() & 0xFF));
        f.push_back(static_cast<uint8_t>((payload.size() >> 8) & 0xFF));
        f.insert(f.end(), payload.begin(), payload.end());
        ssize_t rc = write(fConn, f.data(), f.size());
        (void)rc;
    }

    // The two contacts this mock device knows about.
    static std::string KeyA()
    {
        return "aa00000000000000000000000000000000000000000000000000000000000001";
    }
    static std::string KeyB()
    {
        return "bb00000000000000000000000000000000000000000000000000000000000002";
    }

    ByteBuffer _ContactFrame(const std::string& key_hex, const std::string& name, uint8_t type)
    {
        ByteWriter w;
        w.U8(RESP_CODE_CONTACT);
        w.Bytes(FromHexOrEmpty(key_hex));
        w.U8(type);
        w.U8(0);
        w.U8(EncodePathLen(1, 1));
        ByteBuffer path(64, 0);
        path[0] = 0x7F;
        w.Bytes(path);
        w.StrTruncated(name, 31, 32);
        w.U32(1700000000u);
        w.I32(50100000);
        w.I32(14400000);
        w.U32(1700000001u);
        return w.Take();
    }

    void _HandleCommand(const ByteBuffer& cmd)
    {
        if (cmd.empty())
            return;
        {
            std::lock_guard<std::mutex> g(fLock);
            fCommands.push_back(cmd[0]);
        }
        if (fLog != NULL) {
            if (cmd[0] == CMD_SEND_TXT_MSG && cmd.size() > 13)
                fprintf(fLog, "SEND_TXT_MSG text=%s\n",
                    std::string(cmd.begin() + 13, cmd.end()).c_str());
            else
                fprintf(fLog, "CMD %d\n", cmd[0]);
            fflush(fLog);
        }

        switch (cmd[0]) {
            case CMD_APP_START: {
                // Firmware answers APP_START with SELF_INFO.
                ByteWriter w;
                w.U8(RESP_CODE_SELF_INFO);
                w.U8(ADV_TYPE_CHAT);
                w.U8(20);
                w.U8(22);
                w.Bytes(FromHexOrEmpty(
                    "cc00000000000000000000000000000000000000000000000000000000000003"));
                w.I32(50000000);
                w.I32(14000000);
                w.U8(0);
                w.U8(0);
                w.U8(0);
                w.U8(0);
                w.U32(869525000u);
                w.U32(250000u);
                w.U8(11);
                w.U8(5);
                w.Str("mocknode");
                _Send(w.Take());
                break;
            }
            case CMD_DEVICE_QUERY: {
                ByteWriter w;
                w.U8(RESP_CODE_DEVICE_INFO);
                w.U8(10);   // fw_ver
                w.U8(50);   // max_contacts / 2
                w.U8(2);    // max_channels — keeps the channel sync short
                w.U32(123456);
                w.StrTruncated("build1", 12, 12);
                w.StrTruncated("MockRadio", 40, 40);
                w.StrTruncated("1.8.0", 20, 20);
                w.U8(0);
                w.U8(1);
                _Send(w.Take());
                break;
            }
            case CMD_GET_DEVICE_TIME: {
                ByteWriter w;
                w.U8(RESP_CODE_CURR_TIME);
                w.U32(static_cast<uint32_t>(time(NULL)));
                _Send(w.Take());
                break;
            }
            case CMD_GET_BATT_AND_STORAGE: {
                ByteWriter w;
                w.U8(RESP_CODE_BATT_AND_STORAGE);
                w.U16(4100);
                w.U32(1024);
                w.U32(8192);
                _Send(w.Take());
                break;
            }
            case CMD_GET_CUSTOM_VARS: {
                ByteWriter w;
                w.U8(RESP_CODE_CUSTOM_VARS);
                w.Str("gps:1");
                _Send(w.Take());
                break;
            }
            case CMD_GET_CONTACTS: {
                ByteWriter start;
                start.U8(RESP_CODE_CONTACTS_START);
                start.U32(2);
                _Send(start.Take());
                _Send(_ContactFrame(KeyA(), "alice", ADV_TYPE_CHAT));
                _Send(_ContactFrame(KeyB(), "repeater1", ADV_TYPE_REPEATER));
                ByteBuffer end;
                end.push_back(RESP_CODE_END_OF_CONTACTS);
                _Send(end);
                break;
            }
            case CMD_GET_CHANNEL: {
                uint8_t idx = cmd.size() > 1 ? cmd[1] : 0;
                ByteWriter w;
                w.U8(RESP_CODE_CHANNEL_INFO);
                w.U8(idx);
                if (idx == 0) {
                    w.StrTruncated("general", 32, 32);
                    w.Bytes(FromHexOrEmpty(Channel::kPublicChannelPsk));
                } else {
                    w.StrTruncated("", 32, 32);  // empty slot
                    w.Bytes(ByteBuffer(16, 0));
                }
                _Send(w.Take());
                break;
            }
            case CMD_SYNC_NEXT_MESSAGE: {
                ByteBuffer queued;
                {
                    std::lock_guard<std::mutex> g(fLock);
                    if (!fPushQueue.empty()) {
                        queued = fPushQueue.front();
                        fPushQueue.erase(fPushQueue.begin());
                    }
                }
                if (!queued.empty()) {
                    _Send(queued);
                } else {
                    ByteBuffer none;
                    none.push_back(RESP_CODE_NO_MORE_MESSAGES);
                    _Send(none);
                }
                break;
            }
            case CMD_SEND_TXT_MSG: {
                int n = ++fSentCount;
                // Answer with MSG_SENT carrying an ack code unique to this
                // send, then (optionally) the matching ACK push.  Texts that
                // contain "noack" are never confirmed.
                ByteWriter aw;
                aw.U32(0x11223300u + static_cast<uint32_t>(n));
                ByteBuffer ack = aw.Take();
                std::string text(cmd.begin() + (cmd.size() > 13 ? 13 : cmd.size()), cmd.end());
                bool confirm = fAckOutgoing && text.find("noack") == std::string::npos;
                ByteWriter w;
                w.U8(RESP_CODE_SENT);
                w.U8(0);
                w.Bytes(ack);
                w.U32(3000);
                _Send(w.Take());
                if (confirm) {
                    ByteWriter a;
                    a.U8(PUSH_CODE_SEND_CONFIRMED);
                    a.Bytes(ack);
                    a.U32(450);
                    _Send(a.Take());
                }
                break;
            }
            case CMD_SEND_CHANNEL_TXT_MSG: {
                ByteBuffer ok;
                ok.push_back(RESP_CODE_OK);
                _Send(ok);
                break;
            }
            default: {
                ByteBuffer ok;
                ok.push_back(RESP_CODE_OK);
                _Send(ok);
                break;
            }
        }
    }

    void _Serve()
    {
        // One client at a time; serve the next after it hangs up.
        while (fRunning) {
            fConn = accept(fListen, NULL, NULL);
            if (fConn < 0)
                return;
            if (fLog != NULL) {
                fprintf(fLog, "CONNECTED\n");
                fflush(fLog);
            }
            _ServeOne();
            if (fConn >= 0) {
                close(fConn);
                fConn = -1;
            }
        }
    }

    void _ServeOne()
    {
        ByteBuffer rx;
        uint8_t buf[512];
        while (fRunning) {
            ssize_t n = read(fConn, buf, sizeof(buf));
            if (n <= 0)
                break;
            rx.insert(rx.end(), buf, buf + n);
            while (rx.size() >= FRAME_HEADER_SIZE) {
                if (rx[0] != TX_MARKER) {
                    rx.erase(rx.begin());
                    continue;
                }
                size_t len = rx[1] | (static_cast<size_t>(rx[2]) << 8);
                if (rx.size() < FRAME_HEADER_SIZE + len)
                    break;
                ByteBuffer payload(rx.begin() + FRAME_HEADER_SIZE,
                    rx.begin() + FRAME_HEADER_SIZE + len);
                rx.erase(rx.begin(), rx.begin() + FRAME_HEADER_SIZE + len);
                _HandleCommand(payload);
            }
        }
    }

    int fListen;
    int fConn;
    int fPort;
    std::atomic<bool> fRunning;
    std::atomic<bool> fAckOutgoing;
    std::atomic<int> fSentCount;
    FILE* fLog;
    std::thread fThread;
    std::mutex fLock;
    std::vector<ByteBuffer> fPushQueue;
    std::vector<uint8_t> fCommands;
};

}  // namespace meshy

#endif
