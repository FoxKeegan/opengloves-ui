//clang-format off
#define CROW_LOG_LEVEL 0
#define CROW_ENFORCE_WS_SPEC
#include "crow_all.h"
//clang-format on

#include <sys/stat.h>
#ifndef S_ISREG
#define S_ISREG(m) (((m)&S_IFMT) == S_IFREG)
#endif

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstring>
#endif

#include <chrono>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_set>

#include "json.hpp"
#include "openvr.h"

#ifdef _WIN32
static std::string GetLastErrorAsString() {
  const DWORD errorMessageId = ::GetLastError();
  if (errorMessageId == 0) return std::string();

  LPSTR messageBuffer = nullptr;
  const size_t size = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, errorMessageId,
                                     MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), reinterpret_cast<LPSTR>(&messageBuffer), 0, nullptr);

  std::string message(messageBuffer, size);

  LocalFree(messageBuffer);

  return message;
}
#else
static std::string GetLastErrorAsString() {
  return errno == 0 ? std::string() : std::string(strerror(errno));
}
#endif

crow::response GetSettings(nlohmann::json& json) {
  for (auto& el : json.items()) {
    const std::string& s_sectionName = el.key();
    const char* c_sectionName = s_sectionName.c_str();

    for (auto& el2 : el.value().items()) {
      const std::string& s_keyName = el2.key();
      const char* c_keyName = s_keyName.c_str();
      const nlohmann::json& value = el2.value();

      // Skip __title/__type/etc. fields
      if (s_keyName.find("__") != std::string::npos) continue;

      try {
        vr::EVRSettingsError err = vr::EVRSettingsError::VRSettingsError_None;

        switch (value.type()) {
          case nlohmann::json::value_t::string: {
            char result[256];
            vr::VRSettings()->GetString(c_sectionName, c_keyName, result, sizeof(result), &err);
            json[s_sectionName][s_keyName] = std::string(result);
            break;
          }
          case nlohmann::json::value_t::boolean: {
            bool result = vr::VRSettings()->GetBool(c_sectionName, c_keyName, &err);
            json[s_sectionName][s_keyName] = result;
            break;
          }
          case nlohmann::json::value_t::number_float: {
            float result = vr::VRSettings()->GetFloat(c_sectionName, c_keyName, &err);
            json[s_sectionName][s_keyName] = result;
            break;
          }
          case nlohmann::json::value_t::number_unsigned:
          case nlohmann::json::value_t::number_integer: {
            int32_t result = vr::VRSettings()->GetInt32(c_sectionName, c_keyName, &err);
            json[s_sectionName][s_keyName] = result;
            break;
          }
        }
      } catch (nlohmann::json::exception e) {
        return crow::response{500, "Error parsing json: " + std::string(e.what())};
      }
    }
  }

  return crow::response{200, json.dump()};
}

crow::response SetSettings(const nlohmann::json& json) {
  for (auto& el : json.items()) {
    const std::string& s_sectionName = el.key();
    const char* c_sectionName = s_sectionName.c_str();

    for (auto& el2 : el.value().items()) {
      const std::string& s_keyName = el2.key();
      const char* c_keyName = s_keyName.c_str();
      const nlohmann::json& value = el2.value();

      // Skip __title/__type/etc. fields
      if (s_keyName.find("__") != std::string::npos) continue;

      try {
        vr::EVRSettingsError err = vr::EVRSettingsError::VRSettingsError_None;
        switch (value.type()) {
          case nlohmann::json::value_t::string:
            vr::VRSettings()->SetString(c_sectionName, c_keyName, value.get<std::string>().c_str(), &err);
            break;
          case nlohmann::json::value_t::boolean:
            vr::VRSettings()->SetBool(c_sectionName, c_keyName, value.get<bool>(), &err);
            break;
          case nlohmann::json::value_t::number_float:
            vr::VRSettings()->SetFloat(c_sectionName, c_keyName, value.get<float>(), &err);
            break;
          case nlohmann::json::value_t::number_unsigned:
          case nlohmann::json::value_t::number_integer:
            vr::VRSettings()->SetInt32(c_sectionName, c_keyName, value.get<int>(), &err);
            break;
          default:
            std::stringstream ss;
            ss << "Error finding configuration property value of key1: " << s_sectionName << " key2: " << s_keyName << " value: " << value.type_name() << std::endl;

            return crow::response{500, ss.str()};
        }

        if (err != vr::EVRSettingsError::VRSettingsError_None) {
          std::stringstream ss;
          ss << "Error setting configuration property. Section: " << s_sectionName << " Key: " << s_keyName << " Value: " << value << std::endl;

          return crow::response{500, ss.str()};
        }
      } catch (nlohmann::json::exception e) {
        return crow::response{500, e.what()};
      }
    }
  }

  return crow::response{200, "Successfully saved settings"};
}

#ifdef _WIN32
template <typename T>
static bool ConnectAndSendPipe(const std::string& pipeName, T& data) {
  HANDLE pipeHandle;
  while (1) {
    pipeHandle = CreateFile(pipeName.c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);

    if (pipeHandle != INVALID_HANDLE_VALUE) break;

    if (GetLastError() != ERROR_PIPE_BUSY) {
      return false;
    }

    if (!WaitNamedPipe(pipeName.c_str(), 1000)) {
      return false;
    }
  }

  DWORD dwWritten;

  WriteFile(pipeHandle, (LPCVOID)&data, sizeof(data), &dwWritten, NULL);

  CloseHandle(pipeHandle);

  return true;
}
#else
// Linux: the driver exposes each Windows named pipe as an abstract unix socket with the same name,
// \\.\pipe\vrapplication\ffb\curl\right -> @vrapplication/ffb/curl/right (see the driver's Util/IpcName.h)
template <typename T>
static bool ConnectAndSendPipe(const std::string& pipeName, T& data) {
  static const std::string prefix = "\\\\.\\pipe\\";
  std::string name = pipeName.rfind(prefix, 0) == 0 ? pipeName.substr(prefix.length()) : pipeName;
  for (char& c : name)
    if (c == '\\') c = '/';

  const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return false;

  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  const size_t length = std::min(name.length(), sizeof(addr.sun_path) - 1);
  memcpy(addr.sun_path + 1, name.data(), length);

  bool ok = connect(fd, reinterpret_cast<sockaddr*>(&addr), static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + length)) == 0;
  if (ok) ok = send(fd, &data, sizeof(data), MSG_NOSIGNAL) == static_cast<ssize_t>(sizeof(data));

  const int err = errno;
  close(fd);
  errno = err;
  return ok;
}
#endif

struct PoseCalibrationData {
  PoseCalibrationData(bool start) : start(start){};
  uint8_t start;
};

crow::response PoseCalibration(const nlohmann::json& json) {
  const bool rightHand = json["right_hand"].get<bool>();
  const bool start = json["start"].get<bool>();

  PoseCalibrationData data(start);

  const bool success = ConnectAndSendPipe("\\\\.\\pipe\\vrapplication\\functions\\autocalibrate\\" + std::string(rightHand ? "right" : "left"), data);

  if (success) {
    return crow::response{200, "Successfully set pose calibration"};
  }

  std::stringstream ss;
  ss << "Please make sure that SteamVR is running and the driver is enabled." << std::endl;
  ss << "Error: " << GetLastErrorAsString() << std::endl;
  return {500, ss.str()};
}

struct VRFFBData_t {
  VRFFBData_t(short thumbCurl, short indexCurl, short middleCurl, short ringCurl, short pinkyCurl)
      : thumbCurl(thumbCurl), indexCurl(indexCurl), middleCurl(middleCurl), ringCurl(ringCurl), pinkyCurl(pinkyCurl){};

  short thumbCurl;
  short indexCurl;
  short middleCurl;
  short ringCurl;
  short pinkyCurl;
};

crow::response ServoTest(const nlohmann::json& json) {
  const bool rightHand = json["right_hand"].get<bool>();
  const bool extend = json["extend"].get<bool>();

  const short setCurl = extend ? 1000 : 0;

  VRFFBData_t data(setCurl, setCurl, setCurl, setCurl, setCurl);

  const bool success = ConnectAndSendPipe("\\\\.\\pipe\\vrapplication\\ffb\\curl\\" + std::string(rightHand ? "right" : "left"), data);

  if (success) {
    return {200, "Successfully activated servos"};
  }

  std::stringstream ss;
  ss << "Please make sure that SteamVR is running and the driver is enabled." << std::endl;
  ss << "Error: " << GetLastErrorAsString() << std::endl;

  return {500, ss.str()};
}

vr::EVRInitError InitOpenVR() {
  vr::EVRInitError error;
  VR_Init(&error, vr::VRApplication_Overlay);

  return error;
}

std::string GetOpenVRErrorAsString(vr::EVRInitError err) {
  switch (err) {
    case 108:
    case 126:
      return "A HMD was not found. Please plug it in before trying to use the app.";
    default: {
      std::stringstream ss;
#ifdef _WIN32
      ss << "Unknown Error: " << err << ". Please kill SteamVR (VRServer.exe) in task manager and try again.";
#else
      ss << "Unknown Error: " << err << " (" << vr::VR_GetVRInitErrorAsEnglishDescription(err) << "). Please restart SteamVR and try again.";
#endif

      return ss.str();
    }
  }
}

crow::SimpleApp app;
std::mutex connectionMutex;
std::unordered_set<crow::websocket::connection*> connections;

std::atomic<bool> isRunning = true;

// --serve <dir>: also serve the built UI (public/) so it can be used from a web browser instead of the Tauri shell.
// In that mode browser tabs come and go, so closing the websocket does not shut the sidecar down; it exits with SteamVR.
static std::string g_serveDirectory;

static crow::response ServeStatic(const std::string& requestPath) {
  std::string path = requestPath.empty() ? "index.html" : requestPath;
  if (path.find("..") != std::string::npos) return crow::response(404);

  std::string full = g_serveDirectory + "/" + path;
  struct stat st {};
  if (stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) full = g_serveDirectory + "/index.html";  // single page app routes

  crow::response res;
  res.set_static_file_info_unsafe(full);
  // the UI reads its settings on load, make sure an old copy is never used
  res.add_header("Cache-Control", "no-store");
  return res;
}

static std::atomic<bool> vrShutdownDone = false;
static void ShutdownOpenVR() {
  if (!vrShutdownDone.exchange(true)) vr::VR_Shutdown();
}

void close() {
  for (auto u : connections) u->send_text("shutdown");

  app.stop();

  ShutdownOpenVR();

  isRunning = false;
}

int main(int argc, char** argv) {
  bool openBrowser = false;
  uint16_t port = 18080;
  for (int i = 1; i < argc; i++) {
    const std::string arg = argv[i];
    if (arg == "--serve" && i + 1 < argc) g_serveDirectory = argv[++i];
    else if (arg == "--open") openBrowser = true;
    else if (arg == "--port" && i + 1 < argc) port = static_cast<uint16_t>(std::stoi(argv[++i]));
  }

  vr::EVRInitError initErr = InitOpenVR();
  if (initErr != vr::EVRInitError::VRInitError_None) {
    std::cerr << GetOpenVRErrorAsString(initErr) << std::endl;
    return 1;
  }

  std::cout << "initialised" << std::endl;

  CROW_ROUTE(app, "/settings/get").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
    auto json = nlohmann::json::parse(req.body, nullptr, true, true);

    return GetSettings(json);
  });

  CROW_ROUTE(app, "/settings/set").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
    auto json = nlohmann::json::parse(req.body, nullptr, true, true);

    return SetSettings(json);
  });

  CROW_ROUTE(app, "/functions/pose_calibration").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
    auto json = nlohmann::json::parse(req.body, nullptr, true, true);

    return PoseCalibration(json);
  });

  CROW_ROUTE(app, "/functions/servo_test").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
    auto json = nlohmann::json::parse(req.body, nullptr, true, true);

    return ServoTest(json);
  });

  CROW_ROUTE(app, "/ping")([]() { return "Pong"; });

  if (g_serveDirectory.empty()) {
    CROW_ROUTE(app, "/")([]() { return "Pong"; });
  } else {
    CROW_ROUTE(app, "/")([]() { return ServeStatic(""); });
    // catch-all (only used when no API route matches, so /ws keeps working)
    CROW_CATCHALL_ROUTE(app)([](const crow::request& req) {
      if (req.method != crow::HTTPMethod::Get) return crow::response(404);
      std::string path = req.url;
      if (const size_t q = path.find('?'); q != std::string::npos) path.erase(q);
      while (!path.empty() && path.front() == '/') path.erase(0, 1);
      return ServeStatic(path);
    });
  }

  CROW_ROUTE(app, "/ws")
      .websocket(&app)
      .onaccept([&](const crow::request& req, void** userdata) { return true; })
      .onopen([&](crow::websocket::connection& conn) {
        std::cout << "user connected" << std::endl;
        std::lock_guard<std::mutex> _(connectionMutex);
        connections.insert(&conn);
      })
      .onclose([&](crow::websocket::connection& conn, const std::string& reason) {
        CROW_LOG_INFO << "websocket connection closed: " << reason;
        std::lock_guard<std::mutex> _(connectionMutex);
        connections.erase(&conn);
        if (!g_serveDirectory.empty()) return;  // browser mode: tabs may close and reopen
        isRunning = false;

        close();

        exit(0);
      })
      .onmessage([&](crow::websocket::connection& /*conn*/, const std::string& data, bool is_binary) {
        std::lock_guard<std::mutex> _(connectionMutex);
        if (data == "shutdown" && g_serveDirectory.empty()) close();
      });

  app.loglevel(crow::LogLevel::Warning);

  // localhost only: the API can rewrite SteamVR settings
  std::thread serverThread = std::thread([&]() { app.bindaddr("127.0.0.1").port(port).multithreaded().run();
    // run() returns when the server stops (Crow handles SIGINT/SIGTERM): leave the main loop too
    isRunning = false;
  });

  if (!g_serveDirectory.empty()) {
    const std::string url = "http://localhost:" + std::to_string(port) + "/";
    std::cout << "OpenGloves UI: " << url << std::endl;
#ifndef _WIN32
    if (openBrowser) {
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
      if (fork() == 0) {
        setsid();
        execlp("xdg-open", "xdg-open", url.c_str(), (char*)nullptr);
        _exit(127);
      }
    }
#endif
  }

  while (isRunning) {
    vr::VREvent_t event;
    while (vr::VRSystem()->PollNextEvent(&event, sizeof event)) {
      switch (event.eventType) {
        case vr::VREvent_Quit:
          vr::VRSystem()->AcknowledgeQuit_Exiting();
          std::cout << "shutdown" << std::endl;
          close();
          break;
      }
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }

  app.stop();
  if (serverThread.joinable()) serverThread.join();
  ShutdownOpenVR();

  std::cout << "closing program" << std::endl;
  return 0;
}