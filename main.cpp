#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>

using namespace std;


int sock;
string target = "127.0.0.1";
int    port   = 9000;

void sendLine(const string& line) {
    string msg = line + "\n";
    send(sock, msg.c_str(), msg.size(), 0);
}

string recvLine() {
    string result;
    char c;
    while (recv(sock, &c, 1, 0) > 0) {
        if (c == '\n') break;
        result += c;
    }
    return result;
}

string recvExact(size_t n) {
    string buf(n, '\0');
    size_t received = 0;
    while (received < n) {
        int got = recv(sock, &buf[received], n - received, 0);
        if (got <= 0) break;
        received += got;
    }
    return buf;
}

vector<string> splitLine(const string& line) {
    istringstream iss(line);
    vector<string> parts;
    string word;
    while (iss >> word)
        parts.push_back(word);
    return parts;
}

bool connectToServer() {
    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        cerr << "Failed to create socket\n";
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(port);
    inet_pton(AF_INET, target.c_str(), &addr.sin_addr);

    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        cerr << "Failed to connect to " << target << ":" << port << "\n";
        return false;
    }
    return true;
}

void doList() {
    sendLine("LIST");
    string response = recvLine();
    auto parts = splitLine(response);

    if (parts.empty() || parts[0] != "200") {
        cerr << "Error: " << response << "\n";
        return;
    }

    int count = (parts.size() >= 3) ? stoi(parts[2]) : 0;
    cout << "Found " << count << " item(s):\n";
    for (int i = 0; i < count; i++)
        cout << "  " << recvLine() << "\n";
}

void doGet(const string& hash, const string& outputPath) {
    sendLine("GET " + hash);
    string response = recvLine();
    auto parts = splitLine(response);

    if (parts.empty()) {
        cerr << "No response from server.\n";
        return;
    }
    if (parts[0] == "404") {
        cerr << "Error: item with hash '" << hash << "' was not found on the server.\n";
        return;
    }
    if (parts[0] != "200") {
        cerr << "Server returned an error: " << response << "\n";
        return;
    }

    if (parts.size() < 4) {
        cerr << "Invalid 200 OK response format: " << response << "\n";
        return;
    }

    size_t length = stoull(parts[2]);
    string description = parts[3];
    for (size_t i = 4; i < parts.size(); i++)
        description += " " + parts[i];

    cout << "Downloading '" << description << "' (" << length << " bytes)\n";

    string data = recvExact(length);

    string outFile = outputPath.empty() ? ("down_" + description) : outputPath;

    ofstream file(outFile, ios::binary);
    if (!file) {
        cerr << "Cannot create output file: " << outFile << "\n";
        return;
    }
    file.write(data.c_str(), data.size());
    file.close();
    cout << "Saved " << data.size() << " bytes to '" << outFile << "'\n";
}

void doUpload(const string& filepath, const string& desc) {
    ifstream file(filepath, ios::binary);
    if (!file) {
        cerr << "Error: cannot open file '" << filepath << "'\n";
        return;
    }

    string data((istreambuf_iterator<char>(file)), istreambuf_iterator<char>());
    file.close();

    cout << "Uploading '" << filepath << "' (" << data.size() << " bytes)...\n";

    sendLine("UPLOAD " + to_string(data.size()) + " " + desc);
    send(sock, data.c_str(), data.size(), 0);

    string response = recvLine();
    auto parts = splitLine(response);

    if (parts.size() >= 3 && parts[0] == "200") {
        cout << "File successfully uploaded. Hash: " << parts[2] << "\n";
    } else if (parts.size() >= 3 && parts[0] == "409") {
        cerr << "Error: file with hash '" << parts[2] << "' already exists on the server.\n";
    } else {
        cerr << "Server returned an error: " << response << "\n";
    }
}

void doDelete(const string& hash) {
    sendLine("DELETE " + hash);
    string response = recvLine();
    string trimmed = response;

    if (trimmed == "200 OK") {
        cout << "Successfully deleted item with hash: " << hash << "\n";
    } else if (trimmed == "404 NOT_FOUND") {
        cerr << "Error: item with hash '" << hash << "' was not found on the server.\n";
    } else if (trimmed == "400 BAD_REQUEST") {
        cerr << "Error: server reported a bad request format.\n";
    } else if (trimmed == "500 SERVER_ERROR") {
        cerr << "Error: server encountered an internal error.\n";
    } else {
        cerr << "Server returned an unexpected error: " << trimmed << "\n";
    }
}

void printHelp() {
    cout << "Commands:\n"
         << "  list\n"
         << "  get <hash> [output_file]\n"
         << "  upload <file> <description>\n"
         << "  delete <hash>\n"
         << "  help\n"
         << "  quit\n";
}

int main(int argc, char* argv[]) {
    // optional: ./client <ip> <port>
    if (argc >= 2) target = argv[1];
    if (argc >= 3) port   = stoi(argv[2]);

    if (!connectToServer()) return 1;
    cout << "Connected to " << target << ":" << port << "\n";
    printHelp();

    string line;
    while (true) {
        cout << "> ";
        if (!getline(cin, line)) break;  // EOF

        auto parts = splitLine(line);
        if (parts.empty()) continue;

        string cmd = parts[0];

        if (cmd == "list") {
            doList();

        } else if (cmd == "get") {
            if (parts.size() < 2) {
                cerr << "Usage: get <hash> [output_file]\n";
                continue;
            }
            string outFile = (parts.size() >= 3) ? parts[2] : "";
            doGet(parts[1], outFile);

        } else if (cmd == "upload") {
            if (parts.size() < 3) {
                cerr << "Usage: upload <file> <description>\n";
                continue;
            }
            doUpload(parts[1], parts[2]);

        } else if (cmd == "delete") {
            if (parts.size() < 2) {
                cerr << "Usage: delete <hash>\n";
                continue;
            }
            doDelete(parts[1]);

        } else if (cmd == "help") {
            printHelp();

        } else if (cmd == "quit" || cmd == "exit") {
            break;

        } else {
            cerr << "Unknown command '" << cmd << "'. Type 'help' for a list.\n";
        }
    }

    close(sock);
    return 0;
}
