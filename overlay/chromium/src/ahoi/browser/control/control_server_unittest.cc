// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_server.h"

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_prefs.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/files/scoped_file.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/run_loop.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "base/values.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::control {
namespace {

bool StoreToken(const std::string&, const std::string&) {
  return true;
}

// One blocking-connect, non-blocking-read client of the real socket.
class Client {
 public:
  explicit Client(const base::FilePath& socket_path)
      : fd_(socket(AF_UNIX, SOCK_STREAM, 0)) {
    sockaddr_un address = {};
    address.sun_family = AF_UNIX;
    base::span(address.sun_path)
        .copy_prefix_from(base::span(socket_path.value()));
    connected_ = connect(fd_.get(), reinterpret_cast<sockaddr*>(&address),
                         sizeof(address)) == 0;
  }

  bool connected() const { return connected_; }

  void Send(const std::string& frame) {
    const std::string line = frame + "\n";
    ASSERT_EQ(write(fd_.get(), line.data(), line.size()),
              static_cast<ssize_t>(line.size()));
  }

  std::optional<base::DictValue> TakeFrame() {
    char chunk[4096];
    const ssize_t received = recv(fd_.get(), chunk, sizeof(chunk), MSG_DONTWAIT);
    if (received > 0) {
      input_.append(chunk, static_cast<size_t>(received));
    }
    const size_t newline = input_.find('\n');
    if (newline == std::string::npos) {
      return std::nullopt;
    }
    std::optional<base::Value> parsed = base::JSONReader::Read(
        input_.substr(0, newline), base::JSON_PARSE_RFC);
    input_.erase(0, newline + 1);
    if (!parsed || !parsed->is_dict()) {
      return std::nullopt;
    }
    return std::move(*parsed).TakeDict();
  }

 private:
  base::ScopedFD fd_;
  bool connected_ = false;
  std::string input_;
};

void Pump(base::TimeDelta delay) {
  base::RunLoop loop;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, loop.QuitClosure(), delay);
  loop.Run();
}

std::optional<base::DictValue> NextFrame(Client& client) {
  for (int i = 0; i < 1000; ++i) {
    if (std::optional<base::DictValue> frame = client.TakeFrame()) {
      return frame;
    }
    Pump(base::Milliseconds(5));
  }
  return std::nullopt;
}

std::string Mutate(int id) {
  return "{\"jsonrpc\":\"2.0\",\"id\":" + base::NumberToString(id) +
         ",\"method\":\"test.mutate\",\"params\":{},\"request_id\":\"same\"}";
}

class ControlServerTest : public testing::Test {
 protected:
  void SetUp() override {
    // The temp folder of a macOS user is too long for `sun_path`.
    ASSERT_TRUE(
        directory_.CreateUniqueTempDirUnderPath(base::FilePath("/tmp")));
    RegisterProfilePrefs(prefs_.registry());
    SetControlEnabled(prefs_, true);
    SetTokenStoreForTesting(&StoreToken);
    token_ = CreateControlToken(prefs_, "test", ScopeSet{Scope::kControl});
    environment_.RunUntilIdle();

    server_ = std::make_unique<ControlServer>(&prefs_, directory_.GetPath(),
                                              "Ahoi", "156");
    std::vector<MethodSpec> methods;
    MethodSpec mutate;
    mutate.method = "test.mutate";
    mutate.required_scope = Scope::kControl;
    mutate.mutates_state = true;
    mutate.deferred_handler = base::BindRepeating(
        &ControlServerTest::OnDeferred, base::Unretained(this));
    methods.push_back(std::move(mutate));
    MethodSpec read;
    read.method = "test.read";
    read.required_scope = Scope::kControl;
    read.deferred_handler = base::BindRepeating(
        &ControlServerTest::OnDeferred, base::Unretained(this));
    methods.push_back(std::move(read));
    MethodSpec marker;
    marker.method = "test.marker";
    marker.required_scope = Scope::kControl;
    marker.handler = base::BindRepeating(
        [](const ClientContext&, const base::DictValue&) {
          return ControlResult::Success(base::DictValue());
        });
    methods.push_back(std::move(marker));
    MethodSpec read_write;
    read_write.method = "test.read_write";
    read_write.required_scope = Scope::kControl;
    read_write.mutates_state = true;
    read_write.mutating_param = "value";
    read_write.handler = base::BindRepeating(
        [](const ClientContext&, const base::DictValue&) {
          return ControlResult::Success(base::DictValue());
        });
    methods.push_back(std::move(read_write));
    // A scope the test token does not hold, for the per-step check of `batch`.
    MethodSpec manage;
    manage.method = "test.manage";
    manage.required_scope = Scope::kManage;
    manage.handler = base::BindRepeating(
        [](const ClientContext&, const base::DictValue&) {
          return ControlResult::Success(base::DictValue());
        });
    methods.push_back(std::move(manage));
    server_->SetMethods(std::move(methods));
    ASSERT_TRUE(server_->Start());
  }

  void TearDown() override {
    server_.reset();
    environment_.RunUntilIdle();
    SetTokenStoreForTesting(nullptr);
  }

  void OnDeferred(const ClientContext&,
                  const base::DictValue&,
                  DeferredCompletion done) {
    pending_.push_back(std::move(done));
  }

  std::unique_ptr<Client> Connect() {
    auto client = std::make_unique<Client>(server_->socket_path());
    EXPECT_TRUE(client->connected());
    client->Send(
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session.hello\","
        "\"params\":{\"token\":\"" +
        token_ + "\",\"client\":\"test\"}}");
    std::optional<base::DictValue> hello = NextFrame(*client);
    EXPECT_TRUE(hello && hello->FindBool("ok") == true);
    return client;
  }

  // Everything sent before this has been dispatched when it returns, because
  // the server handles one connection's lines in order.
  void Settle(Client& client) {
    client.Send(
        "{\"jsonrpc\":\"2.0\",\"id\":99,\"method\":\"test.marker\","
        "\"params\":{}}");
    std::optional<base::DictValue> marker = NextFrame(client);
    ASSERT_TRUE(marker);
    EXPECT_EQ(marker->FindInt("id"), 99);
  }

  static ControlResult Done() {
    base::DictValue value;
    value.Set("ok", true);
    return ControlResult::Success(std::move(value));
  }

  base::test::TaskEnvironment environment_;
  base::ScopedTempDir directory_;
  sync_preferences::TestingPrefServiceSyncable prefs_;
  std::string token_;
  std::unique_ptr<ControlServer> server_;
  std::vector<DeferredCompletion> pending_;
};

TEST_F(ControlServerTest, ARetryDuringAMutationHasOneEffectAndTwoAnswers) {
  std::unique_ptr<Client> client = Connect();
  client->Send(Mutate(2));
  client->Send(Mutate(3));
  Settle(*client);
  ASSERT_EQ(pending_.size(), 1u);

  std::move(pending_.front()).Run(Done());
  std::optional<base::DictValue> first = NextFrame(*client);
  std::optional<base::DictValue> second = NextFrame(*client);
  ASSERT_TRUE(first && second);
  std::vector<int> ids = {*first->FindInt("id"), *second->FindInt("id")};
  std::ranges::sort(ids);
  EXPECT_EQ(ids, (std::vector<int>{2, 3}));
  EXPECT_EQ(first->FindInt("revision"), second->FindInt("revision"));
  EXPECT_EQ(*first->FindDict("changed"), *second->FindDict("changed"));

  // After the answer the ordinary cache replays it.
  client->Send(Mutate(4));
  std::optional<base::DictValue> replay = NextFrame(*client);
  ASSERT_TRUE(replay);
  EXPECT_EQ(replay->FindInt("id"), 4);
  EXPECT_EQ(replay->FindInt("revision"), first->FindInt("revision"));
  EXPECT_EQ(pending_.size(), 1u);
}

TEST_F(ControlServerTest, TheReadFormKeepsTheRevisionAndTheWriteAdvancesIt) {
  std::unique_ptr<Client> client = Connect();
  const Revision before = server_->revision();

  client->Send(
      "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"test.read_write\","
      "\"params\":{},\"request_id\":\"same\"}");
  std::optional<base::DictValue> read = NextFrame(*client);
  ASSERT_TRUE(read);
  EXPECT_TRUE(read->FindDict("result"));
  EXPECT_EQ(read->FindInt("revision"), before);
  EXPECT_EQ(server_->revision(), before);

  // The same id on the write form must run, not replay the read.
  client->Send(
      "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"test.read_write\","
      "\"params\":{\"value\":1},\"request_id\":\"same\"}");
  std::optional<base::DictValue> write = NextFrame(*client);
  ASSERT_TRUE(write);
  EXPECT_TRUE(write->FindDict("changed"));
  EXPECT_EQ(write->FindInt("revision"), before + 1);
  EXPECT_EQ(server_->revision(), before + 1);
}

TEST_F(ControlServerTest, ABackgroundStartAcceptsClients) {
  server_->Stop();
  environment_.RunUntilIdle();
  ASSERT_FALSE(server_->running());

  server_->StartInBackground();
  environment_.RunUntilIdle();
  EXPECT_TRUE(server_->running());
  Client client(server_->socket_path());
  EXPECT_TRUE(client.connected());
}

TEST_F(ControlServerTest, ASwitchTurnedOffDuringABackgroundStartLeavesNoSocket) {
  server_->Stop();
  environment_.RunUntilIdle();

  server_->StartInBackground();
  SetControlEnabled(prefs_, false);
  environment_.RunUntilIdle();
  EXPECT_FALSE(server_->running());
  EXPECT_FALSE(base::PathExists(server_->socket_path()));
}

TEST_F(ControlServerTest, AStopDuringABackgroundStartLeavesNoSocket) {
  server_->Stop();
  environment_.RunUntilIdle();

  server_->StartInBackground();
  EXPECT_FALSE(server_->Start());
  server_->Stop();
  environment_.RunUntilIdle();
  EXPECT_FALSE(server_->running());
  EXPECT_FALSE(base::PathExists(server_->socket_path()));
}

TEST_F(ControlServerTest, ADeferredReadIsNeverReplayed) {
  std::unique_ptr<Client> client = Connect();
  const std::string read =
      ",\"method\":\"test.read\",\"params\":{},\"request_id\":\"same\"}";
  client->Send("{\"jsonrpc\":\"2.0\",\"id\":2" + read);
  Settle(*client);
  ASSERT_EQ(pending_.size(), 1u);
  std::move(pending_[0]).Run(Done());
  ASSERT_TRUE(NextFrame(*client));

  client->Send("{\"jsonrpc\":\"2.0\",\"id\":3" + read);
  Settle(*client);
  EXPECT_EQ(pending_.size(), 2u);
}

TEST_F(ControlServerTest, AnAnswerFromBeforeARestartReachesNoNewClient) {
  std::unique_ptr<Client> old_client = Connect();
  old_client->Send(Mutate(2));
  Settle(*old_client);
  ASSERT_EQ(pending_.size(), 1u);

  server_->Stop();
  ASSERT_TRUE(server_->Start());
  std::unique_ptr<Client> client = Connect();
  std::move(pending_.front()).Run(Done());

  // The marker is the first thing this client hears.
  Settle(*client);
}

// --- P12 batch and the Z7 per-client disconnect ------------------------------

std::string Batch(int id, const std::string& steps, bool stop_on_error) {
  return "{\"jsonrpc\":\"2.0\",\"id\":" + base::NumberToString(id) +
         ",\"method\":\"batch\",\"params\":{\"steps\":" + steps +
         ",\"stopOnError\":" + (stop_on_error ? "true" : "false") + "}}";
}

constexpr char kMixedSteps[] =
    "[{\"method\":\"test.marker\"},{\"method\":\"test.manage\"},"
    "{\"method\":\"test.marker\"}]";

TEST_F(ControlServerTest, ABatchChecksTheScopeOfEveryStep) {
  std::unique_ptr<Client> client = Connect();
  client->Send(Batch(5, kMixedSteps, /*stop_on_error=*/true));
  std::optional<base::DictValue> answer = NextFrame(*client);
  ASSERT_TRUE(answer);
  EXPECT_EQ(answer->FindInt("id"), 5);
  const base::DictValue* result = answer->FindDict("result");
  ASSERT_TRUE(result);
  EXPECT_EQ(result->FindInt("completed"), 2);
  EXPECT_EQ(result->FindInt("failed"), 1);
  EXPECT_EQ(result->FindBool("stopped"), true);
  const base::ListValue& steps = *result->FindList("results");
  ASSERT_EQ(steps.size(), 2u);
  EXPECT_EQ(steps[0].GetDict().FindBool("ok"), true);
  EXPECT_EQ(*steps[1].GetDict().FindStringByDottedPath("error.code"),
            "scope_denied");

  client->Send(Batch(6, kMixedSteps, /*stop_on_error=*/false));
  answer = NextFrame(*client);
  ASSERT_TRUE(answer);
  EXPECT_EQ(answer->FindDictByDottedPath("result")->FindInt("completed"), 3);
  EXPECT_EQ(answer->FindDictByDottedPath("result")->FindBool("stopped"),
            false);
}

TEST_F(ControlServerTest, EveryBatchStepGetsItsOwnAuditLine) {
  std::unique_ptr<Client> client = Connect();
  client->Send(Batch(5, kMixedSteps, /*stop_on_error=*/false));
  ASSERT_TRUE(NextFrame(*client));
  server_.reset();
  environment_.RunUntilIdle();

  std::string log;
  ASSERT_TRUE(base::ReadFileToString(
      ControlAuditLog::AuditPathForProfile(directory_.GetPath()), &log));
  auto count = [&log](const std::string& needle) {
    int found = 0;
    for (size_t at = log.find(needle); at != std::string::npos;
         at = log.find(needle, at + 1)) {
      ++found;
    }
    return found;
  };
  EXPECT_EQ(count("\"method\":\"test.marker\""), 2);
  EXPECT_EQ(count("\"method\":\"test.manage\""), 1);
  EXPECT_EQ(count("\"scope_result\":\"scope_denied\""), 1);
  EXPECT_EQ(count("\"method\":\"batch\""), 1);
}

TEST_F(ControlServerTest, ABatchWaitsForADeferredStep) {
  std::unique_ptr<Client> client = Connect();
  client->Send(Batch(
      7, "[{\"method\":\"test.read\"},{\"method\":\"test.marker\"}]", true));
  Settle(*client);
  ASSERT_EQ(pending_.size(), 1u);
  std::move(pending_.front()).Run(Done());
  std::optional<base::DictValue> answer = NextFrame(*client);
  ASSERT_TRUE(answer);
  EXPECT_EQ(answer->FindInt("id"), 7);
  EXPECT_EQ(answer->FindDictByDottedPath("result")->FindInt("completed"), 2);
}

TEST_F(ControlServerTest, AMalformedBatchIsRejectedBeforeAnyStepRuns) {
  std::unique_ptr<Client> client = Connect();
  client->Send(Batch(
      8, "[{\"method\":\"test.read\"},{\"method\":\"batch\"}]", true));
  std::optional<base::DictValue> answer = NextFrame(*client);
  ASSERT_TRUE(answer);
  EXPECT_EQ(*answer->FindStringByDottedPath("error.code"), "invalid_params");
  EXPECT_TRUE(pending_.empty());
}

TEST_F(ControlServerTest, OneClientCanBeDisconnectedAlone) {
  std::unique_ptr<Client> first = Connect();
  std::unique_ptr<Client> second = Connect();
  std::vector<ConnectedClient> clients = server_->ConnectedClients();
  ASSERT_EQ(clients.size(), 2u);
  EXPECT_EQ(clients[0].name, "test");

  server_->DisconnectClient(clients[0].connection_id);
  Pump(base::Milliseconds(50));
  clients = server_->ConnectedClients();
  ASSERT_EQ(clients.size(), 1u);
  EXPECT_EQ(server_->connected_client_count(), 1);
  // Connections are listed in connection order, so the first one went and
  // the second one still gets answers.
  Settle(*second);
}

}  // namespace
}  // namespace ahoi::control
