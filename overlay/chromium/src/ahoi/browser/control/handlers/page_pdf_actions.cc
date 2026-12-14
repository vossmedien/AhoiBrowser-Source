// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/page_pdf_actions.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/control/handlers/page_session.h"
#include "base/base64.h"
#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/strings/string_view_util.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/values.h"
#include "content/public/browser/web_contents.h"
#include "crypto/hash.h"

namespace ahoi::control {
namespace {

// Longest path the contract accepts. macOS allows PATH_MAX (1024) and Linux
// 4096 bytes; the larger bound keeps one shared limit for both.
constexpr size_t kMaxPathBytes = 4096;

// Printing serializes the whole document, so the round trip gets more time than
// a viewport screenshot. It stays bounded: a renderer that never answers must
// not hold the control connection.
constexpr base::TimeDelta kPdfBudget = base::Milliseconds(30000);

// A page can be arbitrarily large. The PDF never travels over the ACP transport
// (only its path and digest do), so this cap only stops a runaway page from
// filling the disk in one call.
constexpr size_t kMaxPdfBytes = 64 * 1024 * 1024;

// PDF files begin with this signature. Checking it keeps a malformed protocol
// answer from replacing a file at the caller's path with garbage.
constexpr std::string_view kPdfSignature = "%PDF-";

// page_actions.cc keeps its own copy of this check in its anonymous namespace,
// so it is not reachable from here and is repeated rather than exported through
// a header the other handler does not need.
std::optional<ControlResult> RejectUnsupportedUrl(
    const content::WebContents& contents) {
  if (contents.GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
    return std::nullopt;
  }
  return ControlResult::Error("unsupported",
                              "only http(s) pages can be printed");
}

// A protocol failure that means "this build has no print backend" is not a
// failed job but an unavailable tool, and the contract has a code for that.
// chrome/browser/devtools/protocol/page_handler.cc answers exactly these
// messages when printing is compiled out or no print manager is attached.
ControlResult PdfFailure(const PageSession::Outcome& outcome) {
  const std::string& message = outcome.message;
  if (message.find("Printing is not available") != std::string::npos ||
      message.find("PrintToPDF is not implemented") != std::string::npos) {
    return ControlResult::Error(
        "unsupported",
        message.empty() ? "this build has no print backend" : message);
  }
  return ControlResult::Error(
      "job_failed",
      message.empty() ? "the PDF could not be rendered" : message);
}

// Runs on a thread pool worker: writes the PDF and posts the answer back to the
// UI sequence, which is the only sequence allowed to finish the control call.
void WritePdfAndReply(scoped_refptr<base::SequencedTaskRunner> ui_runner,
                      base::FilePath path,
                      std::string path_text,
                      std::vector<uint8_t> bytes,
                      std::shared_ptr<DeferredCompletion> completion) {
  ControlResult result;
  // Atomic replace, like workspace.export: a failed write (disk full) must not
  // destroy a file that already sat at the destination.
  if (!base::ImportantFileWriter::WriteFileAtomically(
          path, base::as_string_view(base::span(bytes)))) {
    result = ControlResult::Error(
        "job_failed", "the PDF could not be written to " + path_text);
  } else {
    base::DictValue value;
    value.Set("path", std::move(path_text));
    value.Set("sha256", base::HexEncodeLower(crypto::hash::Sha256(bytes)));
    result = ControlResult::Success(std::move(value));
  }

  ui_runner->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](DeferredCompletion done, ControlResult result) {
            if (done) {
              std::move(done).Run(std::move(result));
            }
          },
          std::move(*completion), std::move(result)));
}

}  // namespace

void Pdf(content::WebContents* contents,
         const ControlParams& params,
         DeferredCompletion done) {
  if (!contents) {
    std::move(done).Run(ControlResult::Error("not_found", "the tab has no page"));
    return;
  }
  const std::string* path_text = params.FindString("path");
  if (!path_text || path_text->empty()) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "path must be a non-empty string"));
    return;
  }
  if (path_text->size() > kMaxPathBytes) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "path exceeds 4096 bytes"));
    return;
  }
  // The browser's working directory is not a place a client can reason about,
  // and `..` would let a call escape the path it named. Both are rejected
  // before anything is rendered.
  base::FilePath path = base::FilePath::FromUTF8Unsafe(*path_text);
  if (!path.IsAbsolute() || path.ReferencesParent()) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params",
        "path must be absolute and must not contain a parent directory"));
    return;
  }
  if (std::optional<ControlResult> rejected = RejectUnsupportedUrl(*contents)) {
    std::move(done).Run(*std::move(rejected));
    return;
  }

  PageSession::AttachResult attach = PageSession::Attach(contents);
  if (!attach.session) {
    std::move(done).Run(ControlResult::Error(std::move(attach.error_code),
                                             std::move(attach.error_message)));
    return;
  }

  // Only parameters this revision's Page.printToPDF declares
  // (third_party/blink/public/devtools_protocol/domains/Page.pdl). Backgrounds
  // are part of what the page looks like, so they are kept; paper size,
  // margins and `transferMode` stay at the protocol default, which returns the
  // PDF as base64 `data`.
  base::DictValue command;
  command.Set("printBackground", true);
  command.Set("displayHeaderFooter", false);

  std::unique_ptr<PageSession> session = std::move(attach.session);
  session->Run(
      "Page.printToPDF", std::move(command), kPdfBudget,
      base::BindOnce(
          [](DeferredCompletion done, base::FilePath path,
             std::string path_text, std::unique_ptr<PageSession> keepalive,
             PageSession::Outcome outcome) {
            if (outcome.status != PageSession::Status::kOk) {
              std::move(done).Run(PdfFailure(outcome));
              return;
            }
            const std::string* encoded = outcome.value.FindString("data");
            if (!encoded || encoded->empty()) {
              std::move(done).Run(ControlResult::Error(
                  "job_failed", "the page returned no PDF data"));
              return;
            }
            std::optional<std::vector<uint8_t>> pdf =
                base::Base64Decode(*encoded);
            if (!pdf || pdf->empty()) {
              std::move(done).Run(ControlResult::Error(
                  "job_failed", "the PDF payload was not base64"));
              return;
            }
            if (pdf->size() > kMaxPdfBytes) {
              std::move(done).Run(ControlResult::Error(
                  "job_failed", "the PDF exceeds 64 MiB"));
              return;
            }
            if (pdf->size() < kPdfSignature.size() ||
                !std::equal(kPdfSignature.begin(), kPdfSignature.end(),
                            pdf->begin())) {
              std::move(done).Run(ControlResult::Error(
                  "job_failed", "the page returned something that is not a "
                                "PDF"));
              return;
            }

            // File I/O may block, which the UI thread forbids, so the write
            // moves to the pool and the answer is posted back here.
            scoped_refptr<base::SequencedTaskRunner> ui_runner =
                base::SequencedTaskRunner::GetCurrentDefault();
            // PostTask destroys the closure when the pool has already shut
            // down, so the completion is shared and can still be run below.
            auto completion =
                std::make_shared<DeferredCompletion>(std::move(done));
            const bool posted = base::ThreadPool::PostTask(
                FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
                base::BindOnce(&WritePdfAndReply, std::move(ui_runner),
                               std::move(path), std::move(path_text),
                               std::move(*pdf), completion));
            if (!posted) {
              DeferredCompletion abandoned = std::move(*completion);
              if (abandoned) {
                std::move(abandoned).Run(ControlResult::Error(
                    "internal",
                    "the browser is shutting down; the PDF was not written"));
              }
            }
          },
          std::move(done), std::move(path), *path_text, std::move(session)));
}

}  // namespace ahoi::control
