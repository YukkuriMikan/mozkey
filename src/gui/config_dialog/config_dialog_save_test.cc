// Copyright 2026, Mozkey contributors.
// SPDX-License-Identifier: BSD-3-Clause
#include "gui/config_dialog/config_dialog.h"

#include <QApplication>
#include <QMessageBox>
#include <QTimer>
#include <memory>

#include "client/client.h"
#include "client/client_mock.h"
#include "testing/mozctest.h"

namespace mozc::gui {

class ConfigDialogSaveTest : public testing::TestWithTempUserProfile,
                             public client::ClientFactoryInterface {
 protected:
  void SetUp() override {
    client::ClientFactory::SetClientFactory(this);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    app_ = std::make_unique<QApplication>(argc_, argv_);
    app_->setAttribute(Qt::AA_DontUseNativeDialogs);
    StartMessageBoxTimer();
    stored_.set_incognito_mode(true);
    dialog_ = std::make_unique<ConfigDialog>();
  }

  void TearDown() override {
    dialog_.reset();
    client::ClientFactory::SetClientFactory(nullptr);
  }

  std::unique_ptr<client::ClientInterface> NewClient() override {
    auto mock = std::make_unique<::testing::NiceMock<client::ClientMock>>();
    ON_CALL(*mock, CheckVersionOrRestartServer).WillByDefault(
        ::testing::Return(true));
    ON_CALL(*mock, GetConfig).WillByDefault([this](config::Config* result) {
      *result = stored_;
      return true;
    });
    ON_CALL(*mock, CompareAndSetConfig).WillByDefault(
        [this](const config::Config& expected, const config::Config& edit,
               config::Config* committed) {
          if (expected.SerializeAsString() != stored_.SerializeAsString()) {
            return commands::Output::CONFIG_UPDATE_CONFLICT;
          }
          stored_ = edit;
          stored_.mutable_general_config()->set_last_modified_time(++writes_);
          *committed = stored_;
          return commands::Output::CONFIG_UPDATE_SUCCESS;
        });
    return mock;
  }

  // Exercise the dialog's save path without applying OS-level IME settings.
  bool Save() {
    config::Config draft;
    dialog_->ConvertToProto(&draft);
    return dialog_->SaveConfig(draft);
  }

  void ResetToDefaults() { dialog_->ResetToDefaults(); }

  config::Config stored_;
  int writes_ = 0;
  int warnings_ = 0;

 private:
  void StartMessageBoxTimer() {
    // Accept the reset confirmation and capture conflict warnings offscreen.
    QObject::connect(&timer_, &QTimer::timeout, [this] {
      auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
      if (box != nullptr) {
        if (box->icon() == QMessageBox::Warning) ++warnings_;
        box->button(QMessageBox::Ok)->click();
      }
    });
    timer_.start(10);
  }

  int argc_ = 1;
  char name_[7] = "config";
  char* argv_[2] = {name_, nullptr};
  std::unique_ptr<QApplication> app_;
  QTimer timer_;
  std::unique_ptr<ConfigDialog> dialog_;
};

TEST_F(ConfigDialogSaveTest, ResetAndSaveTwiceInOneDialog) {
  ResetToDefaults();
  ASSERT_TRUE(Save());
  EXPECT_FALSE(stored_.incognito_mode());
  EXPECT_TRUE(Save());
  EXPECT_EQ(writes_, 2);
  EXPECT_EQ(warnings_, 0);
}

TEST_F(ConfigDialogSaveTest, ExternalEditAfterApplyPreventsOverwrite) {
  ASSERT_TRUE(Save());
  stored_.add_external_dictionary_paths("other.tsv");
  EXPECT_FALSE(Save());
  EXPECT_EQ(writes_, 1);
  EXPECT_EQ(warnings_, 1);
  EXPECT_EQ(stored_.external_dictionary_paths(0), "other.tsv");
}

}  // namespace mozc::gui
