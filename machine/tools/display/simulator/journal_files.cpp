// journal_files.cpp: see journal_files.h

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include "journal_files.h"

static std::string folder, bridge;

static const char PREFIX[] = "journal_";
static const char SUFFIX[] = ".txt";

void journalFilesBegin(const std::string &journalFolder, const std::string &address) {
  folder = journalFolder;
  bridge = address;
}

std::vector<std::string> savedJournals() {
  std::vector<std::string> names;
  if (DIR *files = opendir(folder.c_str())) {
    while (const dirent *file = readdir(files)) {
      const std::string name = file->d_name;
      if (name.compare(0, sizeof(PREFIX) - 1, PREFIX) == 0) {
        names.push_back(name);
      }
    }
    closedir(files);
  }
  std::sort(names.rbegin(), names.rend());   // the date is in the name
  return names;
}

bool openSavedJournal(const std::string &name, std::string &text) {
  const std::vector<std::string> names = savedJournals();
  if (std::find(names.begin(), names.end(), name) == names.end()) {
    return false;   // (a name of the list only, never a path)
  }
  std::ifstream file(folder + "/" + name, std::ios::binary);
  std::ostringstream all;
  all << file.rdbuf();
  text = all.str();
  return true;
}

// What curl prints: the header of the answer, then its text. curl comes with Windows; tools/check.sh talks to the bridge with it too.
static std::string askBridge(const std::string &path) {
  const std::string command = "curl -s -i --connect-timeout 8 -m 40 \"http://" + bridge + path + "\"";
  std::string answer;
  if (FILE *curl = _popen(command.c_str(), "rb")) {
    char part[4096];
    for (size_t size; (size = fread(part, 1, sizeof(part), curl)) > 0;) {
      answer.append(part, size);
    }
    _pclose(curl);
  }
  return answer;
}

static bool addressIsPlain(const std::string &address) {   // it goes in a command line
  return !address.empty() && address.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-:") == std::string::npos;
}

bool readFromMachine(std::string &name, std::string &message) {
  if (!addressIsPlain(bridge)) {
    message = "BRIDGE is not an address: " + bridge;
    return false;
  }
  const std::string answer = askBridge("/command?c=j");
  const size_t headerEnd = answer.find("\r\n\r\n");
  if (headerEnd == std::string::npos) {
    message = "The bridge does not answer at " + bridge + " (Wi-Fi, or switched off).";
    return false;
  }
  const std::string header = answer.substr(0, headerEnd), body = answer.substr(headerEnd + 4);
  const int status = atoi(header.c_str() + header.find(' ') + 1);
  if (status == 503 || status == 504) {
    message = "The bridge answers but not the machine (switched off?), and it kept no journal.";
    return false;
  }
  if (status != 200 || body.compare(0, 7, "JOURNAL") != 0 || body.find("\nEND") == std::string::npos) {
    message = "The journal came cut or is not one (status " + std::to_string(status) + "): try again.";
    return false;
  }

  // The machine off, the bridge gives the journal it kept, with the time it was read at (0: not known)
  static const char COPY[] = "X-Journal-Time:";
  const size_t copyAt = header.find(COPY);
  const bool copy = copyAt != std::string::npos;
  time_t when = copy ? (time_t)atoll(header.c_str() + copyAt + sizeof(COPY) - 1) : time(nullptr);
  if (when == 0) {
    when = time(nullptr);
  }

  char date[32];
  strftime(date, sizeof(date), "%Y-%m-%d_%H-%M-%S", localtime(&when));
  name = PREFIX + std::string(date) + SUFFIX;
  mkdir(folder.c_str());
  std::ofstream file(folder + "/" + name, std::ios::binary);
  file << body;
  file.close();
  if (!file) {
    message = "The journal was read, but it could not be written in " + folder + ".";
    return false;
  }
  message = copy ? "The machine does not answer: this is the journal the bridge kept, read on " + std::string(date) + "." : "Read from the machine, and kept.";
  return true;
}
