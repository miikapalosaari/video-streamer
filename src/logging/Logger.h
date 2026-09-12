#include <string_view>
#include <string>
#include <sstream>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <source_location>
#include <thread>
#include <iomanip>

enum class LogLevel {
    Debug,
    Info,
    Warning,
    Error,
    Critical
};

class Logger {
public:
    
    explicit Logger(LogLevel level = LogLevel::Info) : m_minimumLevel(level) {}
    
    ~Logger() {
        if (m_file.is_open()) {
            m_file.close();
        }
    }

    void setLevel(LogLevel level) {
        std::lock_guard lock(m_mutex);
        m_minimumLevel = level;
    }

    void enableConsole(bool enabled = true) {
        std::lock_guard lock(m_mutex);
        m_consoleEnabled = enabled;
    }

    bool enableFile(const std::filesystem::path path) {
        std::lock_guard lock(m_mutex);
        if (m_file.is_open()) m_file.close(); 
        if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
        m_file.open(path, std::ios::app);
        m_fileEnabled = m_file.is_open();
        return m_fileEnabled;
    }

    void disableFile() {
        std::lock_guard lock(m_mutex);
        if (m_file.is_open()) m_file.close();
        m_fileEnabled = false;
    }

    void debug (std::string_view message, std::source_location location = std::source_location::current()) {
        log(LogLevel::Debug, message, location);
    }

    void warning (std::string_view message, std::source_location location = std::source_location::current()) {
        log(LogLevel::Warning, message, location);
    }
    
    void error (std::string_view message, std::source_location location = std::source_location::current()) {
        log(LogLevel::Error, message, location);
    }
    
    void critical (std::string_view message, std::source_location location = std::source_location::current()) {
        log(LogLevel::Critical, message, location);
    
    }
    
    void info (std::string_view message, std::source_location location = std::source_location::current()) {
        log(LogLevel::Info, message, location);
    }
    
private:

    void log(LogLevel level, std::string_view message, const std::source_location& location) {
        std::lock_guard lock(m_mutex);
        if (level < m_minimumLevel) return;
        
        const auto now = std::chrono::system_clock::now();
        const auto time = std::chrono::system_clock::to_time_t(now);

        std::tm tm {};

#ifdef _WIN32
        localtime_s(&tm, &time);
#else
        localtime_r(&time, &tm);
#endif

        const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;

        std::ostringstream output;
        
        output  << '['
                << std::put_time(&tm, "%Y-%m-%d %H:%M:%S") 
                << '.'
                << std::setfill('0')
                << std::setw(3)
                << milliseconds.count()
                << ']';

        output  << " ["
                << std::setfill(' ')
                << std::left
                << std::setw(8)
                << levelToString(level)
                << ']';

        output  << " [T:" << std::this_thread::get_id() << ']';

        output  << " ["
                << location.file_name() 
                << ':'
                << location.line()
                << ']';

        output  << " ["
                << location.function_name()
                << ']';

        output  << ' ' << message;

        const std::string formatted = output.str();
        if (m_consoleEnabled) std::cout << formatted << std::endl;
        if (m_fileEnabled && m_file.is_open()) {
            m_file << formatted << '\n';
            m_file.flush();
        } 
    }

    static std::string_view levelToString(LogLevel level) {
        switch (level) {
            case LogLevel::Debug: return "DEBUG";
            case LogLevel::Info: return "INFO";
            case LogLevel::Warning: return "WARNING";
            case LogLevel::Error: return "ERROR";
            case LogLevel::Critical: return "CRITICAL";
        }
        return "UNKNOWN";
    }

    LogLevel m_minimumLevel;
    bool m_consoleEnabled = true;
    bool m_fileEnabled = true;
    std::ofstream m_file;
    std::mutex m_mutex;
};
