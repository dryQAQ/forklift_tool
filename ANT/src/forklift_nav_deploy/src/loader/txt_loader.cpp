/**
 * @file txt_loader.cpp
 * @brief TXT 文件加载器实现
 */
#include "forklift_nav_deploy/loader/txt_loader.h"
#include "forklift_nav_deploy/utils/logger.h"
#include <sstream>
#include <iostream>
#include <iomanip>
#include <algorithm>
#include <cctype>
#include <set>

namespace forklift_nav {

// ==================== 辅助方法实现 ====================

namespace {

bool isNumericCarportCode(const std::string& value) {
    return !value.empty() && std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return std::isdigit(ch);
    });
}

std::string carportDisplayName(const std::string& code) {
    return isNumericCarportCode(code) ? "库位" + code : code;
}

} // namespace

std::vector<std::string> TxtLoader::split(const std::string& str, char delim) const {
    std::vector<std::string> result;
    std::stringstream ss(str);
    std::string item;
    while (std::getline(ss, item, delim)) {
        result.push_back(item);
    }
    return result;
}

std::string TxtLoader::trim(const std::string& str) const {
    auto start = std::find_if(str.begin(), str.end(), [](unsigned char ch) {
        return !std::isspace(ch);
    });
    auto end = std::find_if(str.rbegin(), str.rend(), [](unsigned char ch) {
        return !std::isspace(ch);
    }).base();
    return (start < end) ? std::string(start, end) : "";
}

bool TxtLoader::safeStoi(const std::string& str, int& result) const {
    if (str.empty()) return false;
    try {
        result = std::stoi(str);
        return true;
    } catch (...) {
        return false;
    }
}

bool TxtLoader::safeStod(const std::string& str, double& result) const {
    if (str.empty()) return false;
    try {
        result = std::stod(str);
        return true;
    } catch (...) {
        return false;
    }
}

std::string TxtLoader::join(const std::vector<std::string>& vec, const std::string& delim) const {
    std::stringstream ss;
    for (size_t i = 0; i < vec.size(); ++i) {
        if (i > 0) ss << delim;
        ss << vec[i];
    }
    return ss.str();
}

// ==================== 主加载方法 ====================

bool TxtLoader::loadFromDirectory(const std::string& dirPath, MapData& mapData) {
    bool success = true;

    CONSOLE_LOG("=== TxtLoader: 开始加载地图目录 === %s", dirPath.c_str());

    // 完全清除旧地图数据，确保干净加载
    mapData.clear();

    // 按依赖顺序加载
    success &= parseInitPoints(dirPath + "/initpoints.txt", mapData);
    success &= parseInitPaths(dirPath + "/initpaths.txt", mapData);
    success &= parseActions(dirPath + "/actions.txt", mapData);
    success &= parseCharges(dirPath + "/charges.txt", mapData);
    success &= parseDetects(dirPath + "/detects.txt", mapData);
    success &= parseConnects(dirPath + "/connects.txt", mapData);
    success &= parseStops(dirPath + "/stops.txt", mapData);
    success &= parseWaits(dirPath + "/waits.txt", mapData);
    success &= parsePortsToact(dirPath + "/portsToact.txt", mapData);
    success &= parseAssociation(dirPath + "/association.txt", mapData);
    success &= parseCarports(dirPath + "/carports.txt", mapData);

    // 构建索引
    mapData.buildIndex();

    CONSOLE_LOG("=== TxtLoader: 加载完成 ===");

    return success;
}

bool TxtLoader::saveToDirectory(const std::string& dirPath, const MapData& mapData) {
    bool success = true;
    
    success &= saveInitPoints(dirPath + "/initpoints.txt", mapData);
    success &= saveInitPaths(dirPath + "/initpaths.txt", mapData);
    success &= saveActions(dirPath + "/actions.txt", mapData);
    success &= saveCarports(dirPath + "/carports.txt", mapData);
    success &= saveCharges(dirPath + "/charges.txt", mapData);
    success &= saveDetects(dirPath + "/detects.txt", mapData);
    success &= saveConnects(dirPath + "/connects.txt", mapData);
    success &= saveStops(dirPath + "/stops.txt", mapData);
    success &= saveWaits(dirPath + "/waits.txt", mapData);
    success &= savePortsToact(dirPath + "/portsToact.txt", mapData);
    success &= saveAssociation(dirPath + "/association.txt", mapData);
    
    return success;
}

// ==================== 解析方法实现 ====================

bool TxtLoader::parseInitPoints(const std::string& filePath, MapData& mapData) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file: " << filePath << std::endl;
        return false;
    }

    std::string line;
    int lineNum = 0;
    while (std::getline(file, line)) {
        ++lineNum;
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        auto parts = split(line, ',');
        if (parts.size() < 9) {
            std::cerr << "Invalid initpoints line " << lineNum << ": " << line << std::endl;
            continue;
        }

        Station station;
        int val;
        if (!safeStoi(parts[0], val)) {
            std::cerr << "Invalid station ID at line " << lineNum << ": " << parts[0] << std::endl;
            continue;
        }
        station.id = val;

        double dval;
        if (!safeStod(parts[1], dval)) { std::cerr << "Invalid x at line " << lineNum << std::endl; continue; }
        station.pose.position.x = dval;
        if (!safeStod(parts[2], dval)) { std::cerr << "Invalid y at line " << lineNum << std::endl; continue; }
        station.pose.position.y = dval;
        if (!safeStod(parts[3], dval)) { std::cerr << "Invalid z at line " << lineNum << std::endl; continue; }
        station.pose.position.z = dval;
        if (!safeStod(parts[4], dval)) { std::cerr << "Invalid qx at line " << lineNum << std::endl; continue; }
        station.pose.orientation.x = dval;
        if (!safeStod(parts[5], dval)) { std::cerr << "Invalid qy at line " << lineNum << std::endl; continue; }
        station.pose.orientation.y = dval;
        if (!safeStod(parts[6], dval)) { std::cerr << "Invalid qz at line " << lineNum << std::endl; continue; }
        station.pose.orientation.z = dval;
        if (!safeStod(parts[7], dval)) { std::cerr << "Invalid qw at line " << lineNum << std::endl; continue; }
        station.pose.orientation.w = dval;
        if (!safeStoi(parts[8], val)) { std::cerr << "Invalid floor at line " << lineNum << std::endl; continue; }
        station.floor = val;

        mapData.stations.push_back(station);
        mapData.idIndex[station.id] = mapData.stations.size() - 1;
    }

    CONSOLE_LOG("  parseInitPoints: loaded %zu stations", mapData.stations.size());
    return true;
}

bool TxtLoader::parseInitPaths(const std::string& filePath, MapData& mapData) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file: " << filePath << std::endl;
        return false;
    }

    std::string line;
    int lineNum = 0;
    while (std::getline(file, line)) {
        ++lineNum;
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        auto parts = split(line, ',');
        if (parts.size() < 4) {
            std::cerr << "Invalid initpaths line " << lineNum << ": " << line << std::endl;
            continue;
        }

        int fromId, toId, typeVal;
        double speed;
        if (!safeStoi(parts[0], fromId) || !safeStoi(parts[1], toId) ||
            !safeStoi(parts[2], typeVal) || !safeStod(parts[3], speed)) {
            std::cerr << "Invalid path data at line " << lineNum << ": " << line << std::endl;
            continue;
        }
        EPathType type = static_cast<EPathType>(typeVal);

        // 使用哈希索引O(1)查找，而非线性O(n)遍历
        Station* station = mapData.getStation(fromId);
        if (station) {
            OutgoingPath path(toId, type, speed);
            path.sourceOrder = lineNum - 1;
            station->outgoingPaths.push_back(path);
        } else {
            std::cerr << "Warning: Station " << fromId << " not found for path at line " << lineNum << std::endl;
        }
    }
    
    CONSOLE_LOG("  parseInitPaths: loaded paths");
    return true;
}

bool TxtLoader::parseActions(const std::string& filePath, MapData& mapData) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file: " << filePath << std::endl;
        return false;
    }
    
    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        
        // 格式: station_id,''type,param','type,param'',...
        // 每个action由两个部分表示：type部分（''或'开头）和param部分（'或''结尾）
        auto parts = split(line, ',');
        if (parts.empty()) continue;

        int stationId;
        if (!safeStoi(parts[0], stationId)) continue;

        // 找到对应的站点
        Station* station = mapData.getStation(stationId);
        if (!station) continue;

        // 解析动作部分
        size_t i = 1;
        while (i + 1 < parts.size()) {
            std::string typePart = trim(parts[i]);
            std::string paramPart = trim(parts[i + 1]);
            
            // 提取 type: 去掉开头的 '' 或 '
            if (typePart.length() >= 2 && typePart[0] == '\'' && typePart[1] == '\'') {
                typePart = typePart.substr(2);
            } else if (typePart.length() >= 1 && typePart[0] == '\'') {
                typePart = typePart.substr(1);
            } else {
                break;
            }
            
            // 提取 param: 去掉结尾的 ' 或 ''
            if (paramPart.length() >= 2 && paramPart.back() == '\'' && paramPart[paramPart.length()-2] == '\'') {
                paramPart = paramPart.substr(0, paramPart.length() - 2);
            } else if (paramPart.length() >= 1 && paramPart.back() == '\'') {
                paramPart = paramPart.substr(0, paramPart.length() - 1);
            } else {
                break;
            }
            
            int typeVal;
            double param;
            if (safeStoi(typePart, typeVal) && safeStod(paramPart, param)) {
                EActionType type = static_cast<EActionType>(typeVal);
                station->actions.emplace_back(type, param);
            }
            i += 2;
        }
    }

    CONSOLE_LOG("  parseActions: loaded");
    return true;
}

bool TxtLoader::parseCarports(const std::string& filePath, MapData& mapData) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open carports file: " << filePath << std::endl;
        return false;
    }

    CONSOLE_LOG("DEBUG: parseCarports opened file successfully: %s", filePath.c_str());

    int loadedCount = 0;
    std::string line;
    std::set<std::string> seenCarportNames;  // 用于检测重复库位名称
    std::string duplicateError;  // 记录重复的库位名称
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        CONSOLE_LOG("DEBUG: parseCarports line: %s", line.c_str());

        // 格式: carport_code_or_name,station_id,action_type,param
        auto parts = split(line, ',');
        CONSOLE_LOG("DEBUG: parts.size()=%zu", parts.size());
        if (parts.size() < 4) continue;

        const std::string carportCode = parts[0];
        const std::string carportName = carportDisplayName(carportCode);

        // 检查库位名称是否重复
        if (!carportName.empty()) {
            if (seenCarportNames.count(carportName) > 0) {
                // 发现重复名称
                if (duplicateError.empty()) {
                    duplicateError = "Duplicate carport name found: '" + carportName + "'";
                }
                std::cerr << "ERROR: Duplicate carport name '" << carportName << "' in line: " << line << std::endl;
                // 跳过这一行，不加载
                continue;
            }
            seenCarportNames.insert(carportName);
        }

        int stationId;
        if (!safeStoi(parts[1], stationId)) continue;
        Station* station = mapData.getStation(stationId);
        CONSOLE_LOG("DEBUG: stationId=%d, station=%s", stationId, station ? "found" : "NOT FOUND");
        if (!station) continue;

        station->carport = std::make_unique<CarportConfig>(carportName);
        station->carport->code = carportCode;
        CONSOLE_LOG("DEBUG: Set carport name='%s', code='%s' for station %d",
                    carportName.c_str(), carportCode.c_str(), stationId);
        loadedCount++;

        // 添加动作
        int typeVal;
        double param;
        if (safeStoi(parts[2], typeVal) && safeStod(parts[3], param)) {
            EActionType type = static_cast<EActionType>(typeVal);
            station->carport->actions.emplace_back(type, param);
        }

        // 解析通道宽度（可选第5个字段）
        if (parts.size() >= 5) {
            double width;
            if (safeStod(parts[4], width)) {
                station->carport->width = width;
                CONSOLE_LOG("DEBUG: Set carport width=%.2f for station %d", width, stationId);
            }
        }
    }

    // 如果发现重复库位名称，只输出警告信息，继续加载
    if (!duplicateError.empty()) {
        std::cerr << "WARNING: " << duplicateError << " (skipped)" << std::endl;
    }

    CONSOLE_LOG("DEBUG: parseCarports loaded %d carport configs", loadedCount);
    return true;
}

bool TxtLoader::parseCharges(const std::string& filePath, MapData& mapData) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file: " << filePath << std::endl;
        return false;
    }
    
    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        
        // 格式: station_id,'charger_ip','vehicle_ips'
        // 使用智能解析，正确处理引号内部的逗号
        std::vector<std::string> parts;
        size_t pos = 0;
        while (pos < line.length()) {
            // 跳过空白
            while (pos < line.length() && std::isspace(line[pos])) pos++;
            if (pos >= line.length()) break;
            
            // 检查是否以引号开头
            if (line[pos] == '\'') {
                // 找到配对的结束引号
                size_t end = pos + 1;
                while (end < line.length()) {
                    if (line[end] == '\'' && (end + 1 >= line.length() || line[end + 1] == ',' || std::isspace(line[end + 1]))) {
                        break;
                    }
                    end++;
                }
                std::string quoted = line.substr(pos + 1, end - pos - 1);
                parts.push_back(quoted);
                pos = end + 1;
            } else {
                // 非引号字段，找下一个逗号
                size_t end = line.find(',', pos);
                if (end == std::string::npos) end = line.length();
                parts.push_back(trim(line.substr(pos, end - pos)));
                pos = end;
            }
            // 跳过逗号
            while (pos < line.length() && line[pos] == ',') pos++;
        }
        
        if (parts.size() < 3) continue;

        int stationId;
        if (!safeStoi(parts[0], stationId)) continue;
        Station* station = mapData.getStation(stationId);
        if (!station) continue;
        
        station->charge = std::make_unique<ChargeConfig>();
        station->charge->chargerIp = parts[1];
        
        // 解析绑定车辆IP (parts[2] 内部可能包含逗号)
        auto vehicleIps = split(parts[2], ',');
        for (const auto& ip : vehicleIps) {
            std::string trimmedIp = trim(ip);
            if (!trimmedIp.empty()) {
                station->charge->vehicleIps.push_back(trimmedIp);
            }
        }
    }
    
    CONSOLE_LOG("  parseCharges: loaded");
    return true;
}

bool TxtLoader::parseDetects(const std::string& filePath, MapData& mapData) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file: " << filePath << std::endl;
        return false;
    }
    
    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        
        // 格式: station_id,'module,type','module,type',request,action_type,cmd
        auto parts = split(line, ',');
        if (parts.size() < 6) continue;

        int stationId;
        if (!safeStoi(parts[0], stationId)) continue;
        Station* station = mapData.getStation(stationId);
        if (!station) continue;

        station->detect = std::make_unique<DetectConfig>();

        // 解析模块绑定
        // 格式: station_id,''code,type','code,type',...,request,action_type,cmd
        // 每个模块由两个部分表示：code部分（''或'开头）和type部分（'或''结尾）
        // 例如: ''A,0' 分割为 ["''A", "0'"]
        //      ''A,0','B,0'' 分割为 ["''A", "0'", "'B", "0''"]
        size_t i = 1;
        while (i + 1 < parts.size()) {
            std::string codePart = trim(parts[i]);
            std::string typePart = trim(parts[i + 1]);
            
            // 提取 code: 去掉开头的 '' 或 '
            if (codePart.length() >= 2 && codePart[0] == '\'' && codePart[1] == '\'') {
                codePart = codePart.substr(2);
            } else if (codePart.length() >= 1 && codePart[0] == '\'') {
                codePart = codePart.substr(1);
            } else {
                // 不是模块开始
                break;
            }
            
            // 提取 type: 去掉结尾的 ' 或 ''
            if (typePart.length() >= 2 && typePart.back() == '\'' && typePart[typePart.length()-2] == '\'') {
                typePart = typePart.substr(0, typePart.length() - 2);
            } else if (typePart.length() >= 1 && typePart.back() == '\'') {
                typePart = typePart.substr(0, typePart.length() - 1);
            } else {
                // 不是类型结束
                break;
            }
            
            int typeVal;
            if (safeStoi(typePart, typeVal)) {
                station->detect->modules.emplace_back(codePart, typeVal);
            }
            i += 2;  // 消耗两个部分
        }

        // 解析参数
        if (i < parts.size()) {
            safeStoi(parts[i++], station->detect->request);
        }
        if (i < parts.size()) {
            safeStoi(parts[i++], station->detect->actionType);
        }
        if (i < parts.size()) {
            safeStoi(parts[i], station->detect->cmd);
        }
    }
    
    CONSOLE_LOG("  parseDetects: loaded");
    return true;
}

bool TxtLoader::parseConnects(const std::string& filePath, MapData& mapData) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file: " << filePath << std::endl;
        return false;
    }
    
    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        
        // 格式: station_id,'module,type','module,type',request,action_type,cmd
        auto parts = split(line, ',');
        if (parts.size() < 6) continue;

        int stationId;
        if (!safeStoi(parts[0], stationId)) continue;
        Station* station = mapData.getStation(stationId);
        if (!station) continue;

        station->connect = std::make_unique<ConnectConfig>();

        // 解析模块绑定
        // 格式: station_id,''code,type','code,type',...,request,action_type,cmd
        // 每个模块由两个部分表示：code部分（''或'开头）和type部分（'或''结尾）
        size_t i = 1;
        while (i + 1 < parts.size()) {
            std::string codePart = trim(parts[i]);
            std::string typePart = trim(parts[i + 1]);
            
            // 提取 code: 去掉开头的 '' 或 '
            if (codePart.length() >= 2 && codePart[0] == '\'' && codePart[1] == '\'') {
                codePart = codePart.substr(2);
            } else if (codePart.length() >= 1 && codePart[0] == '\'') {
                codePart = codePart.substr(1);
            } else {
                break;
            }
            
            // 提取 type: 去掉结尾的 ' 或 ''
            if (typePart.length() >= 2 && typePart.back() == '\'' && typePart[typePart.length()-2] == '\'') {
                typePart = typePart.substr(0, typePart.length() - 2);
            } else if (typePart.length() >= 1 && typePart.back() == '\'') {
                typePart = typePart.substr(0, typePart.length() - 1);
            } else {
                break;
            }
            
            int typeVal;
            if (safeStoi(typePart, typeVal)) {
                station->connect->modules.emplace_back(codePart, typeVal);
            }
            i += 2;
        }

        // 解析参数
        if (i < parts.size()) {
            safeStoi(parts[i++], station->connect->request);
        }
        if (i < parts.size()) {
            safeStoi(parts[i++], station->connect->actionType);
        }
        if (i < parts.size()) {
            safeStoi(parts[i], station->connect->cmd);
        }
    }

    return true;
}

bool TxtLoader::parseStops(const std::string& filePath, MapData& mapData) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file: " << filePath << std::endl;
        return false;
    }

    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        // 格式: station_id,'vehicle_ips' (vehicle_ips 内部可能包含逗号)
        std::vector<std::string> parts;
        size_t pos = 0;
        while (pos < line.length()) {
            while (pos < line.length() && std::isspace(line[pos])) pos++;
            if (pos >= line.length()) break;
            
            if (line[pos] == '\'') {
                size_t end = pos + 1;
                while (end < line.length()) {
                    if (line[end] == '\'' && (end + 1 >= line.length() || line[end + 1] == ',' || std::isspace(line[end + 1]))) {
                        break;
                    }
                    end++;
                }
                std::string quoted = line.substr(pos + 1, end - pos - 1);
                parts.push_back(quoted);
                pos = end + 1;
            } else {
                size_t end = line.find(',', pos);
                if (end == std::string::npos) end = line.length();
                parts.push_back(trim(line.substr(pos, end - pos)));
                pos = end;
            }
            while (pos < line.length() && line[pos] == ',') pos++;
        }

        if (parts.size() < 2) continue;

        int stationId;
        if (!safeStoi(parts[0], stationId)) continue;
        Station* station = mapData.getStation(stationId);
        if (!station) continue;

        station->stop = std::make_unique<StopConfig>();
        
        // 解析车辆IP (parts[1] 内部可能包含逗号)
        auto vehicleIps = split(parts[1], ',');
        for (const auto& ip : vehicleIps) {
            std::string trimmedIp = trim(ip);
            if (!trimmedIp.empty()) {
                station->stop->vehicleIps.push_back(trimmedIp);
            }
        }
    }
    
    CONSOLE_LOG("  parseStops: loaded");
    return true;
}

bool TxtLoader::parseWaits(const std::string& filePath, MapData& mapData) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file: " << filePath << std::endl;
        return false;
    }
    
    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        
        // 格式: station_id,walk_request
        auto parts = split(line, ',');
        if (parts.size() < 2) continue;

        int stationId;
        if (!safeStoi(parts[0], stationId)) continue;
        Station* station = mapData.getStation(stationId);
        if (!station) continue;

        int walkRequest;
        if (safeStoi(parts[1], walkRequest)) {
            station->wait = std::make_unique<WaitConfig>(walkRequest);
        }
    }

    CONSOLE_LOG("  parseWaits: loaded");
    return true;
}

bool TxtLoader::parsePortsToact(const std::string& filePath, MapData& mapData) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file: " << filePath << std::endl;
        return false;
    }

    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        // 格式: carport_station_id,action_station_id,action_index
        auto parts = split(line, ',');
        if (parts.size() < 3) continue;

        int carportStationId, actionStationId, actionIndex;
        if (!safeStoi(parts[0], carportStationId) ||
            !safeStoi(parts[1], actionStationId) ||
            !safeStoi(parts[2], actionIndex)) continue;

        Station* carportStation = mapData.getStation(carportStationId);
        if (carportStation) {
            carportStation->linkedActions.emplace_back(actionStationId, actionIndex);
        }
    }

    CONSOLE_LOG("  parsePortsToact: loaded");
    return true;
}

bool TxtLoader::parseAssociation(const std::string& filePath, MapData& mapData) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open association file: " << filePath << std::endl;
        return false;
    }

    std::string line;
    int lineNum = 0;
    int totalAdded = 0;
    int totalFailed = 0;
    while (std::getline(file, line)) {
        ++lineNum;
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        // 找前3个逗号的位置（regionId, regionName, regionType），第4个逗号之后全为 memberIds
        size_t pos1 = line.find(',');
        if (pos1 == std::string::npos) {
            std::cerr << "Invalid association line " << lineNum << ": no comma" << std::endl;
            continue;
        }
        size_t pos2 = line.find(',', pos1 + 1);
        if (pos2 == std::string::npos) {
            std::cerr << "Invalid association line " << lineNum << ": less than 2 commas" << std::endl;
            continue;
        }
        size_t pos3 = line.find(',', pos2 + 1);
        if (pos3 == std::string::npos) {
            std::cerr << "Invalid association line " << lineNum << ": less than 3 commas" << std::endl;
            continue;
        }

        // regionId
        std::string regionIdStr = trim(line.substr(0, pos1));
        int regionId;
        if (!safeStoi(regionIdStr, regionId)) {
            std::cerr << "Invalid region ID at line " << lineNum << ": " << regionIdStr << std::endl;
            continue;
        }

        // regionName（去掉首尾引号）
        std::string regionName = trim(line.substr(pos1 + 1, pos2 - pos1 - 1));
        if (!regionName.empty() && regionName.front() == '\'' && regionName.back() == '\'') {
            regionName = regionName.substr(1, regionName.length() - 2);
        }

        // regionType（去掉首尾引号）
        std::string regionTypeStr = trim(line.substr(pos2 + 1, pos3 - pos2 - 1));
        if (!regionTypeStr.empty() && regionTypeStr.front() == '\'' && regionTypeStr.back() == '\'') {
            regionTypeStr = regionTypeStr.substr(1, regionTypeStr.length() - 2);
        }
        ERegionType regionType = EnumHelper::stringToRegionType(regionTypeStr);

        // memberIds：pos3 之后的所有内容（去掉首尾引号）
        std::string memberIdsRaw = trim(line.substr(pos3 + 1));
        if (!memberIdsRaw.empty() && memberIdsRaw.front() == '\'' && memberIdsRaw.back() == '\'') {
            memberIdsRaw = memberIdsRaw.substr(1, memberIdsRaw.length() - 2);
        }

        // 按逗号拆分成员ID（memberIdsRaw 里不再有引号包裹）
        auto memberIds = split(memberIdsRaw, ',');

        RegionInfo regionInfo(regionId, regionName, regionType);
        for (const auto& idStr : memberIds) {
            int memberId;
            if (safeStoi(trim(idStr), memberId)) {
                Station* station = mapData.getStation(memberId);
                if (station) {
                    station->regions.push_back(regionInfo);
                    ++totalAdded;
                } else {
                    std::cerr << "Station " << memberId << " not found (region " << regionName
                              << " line " << lineNum << ")" << std::endl;
                    ++totalFailed;
                }
            }
        }
    }

    CONSOLE_LOG("parseAssociation: %d associations added, %d failed (station not found)",
                totalAdded, totalFailed);
    return true;
}

// ==================== 保存方法实现 ====================

bool TxtLoader::saveInitPoints(const std::string& filePath, const MapData& mapData) const {
    std::ofstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file for write: " << filePath << std::endl;
        return false;
    }
    
    file << std::fixed << std::setprecision(6);
    for (const auto& station : mapData.stations) {
        file << station.id << ","
             << station.pose.position.x << ","
             << station.pose.position.y << ","
             << station.pose.position.z << ","
             << station.pose.orientation.x << ","
             << station.pose.orientation.y << ","
             << station.pose.orientation.z << ","
             << station.pose.orientation.w << ","
             << station.floor << "\n";
    }
    
    return true;
}

bool TxtLoader::saveInitPaths(const std::string& filePath, const MapData& mapData) const {
    std::ofstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file for write: " << filePath << std::endl;
        return false;
    }
    
    struct OrderedPath {
        const Station* station;
        const OutgoingPath* path;
        int fallbackOrder;
    };
    std::vector<OrderedPath> paths;
    int fallbackOrder = 0;
    for (const auto& station : mapData.stations) {
        for (const auto& path : station.outgoingPaths) {
            paths.push_back(OrderedPath{&station, &path, fallbackOrder++});
        }
    }
    std::stable_sort(paths.begin(), paths.end(), [](const OrderedPath& lhs, const OrderedPath& rhs) {
        const bool lhsHasOrder = lhs.path->sourceOrder >= 0;
        const bool rhsHasOrder = rhs.path->sourceOrder >= 0;
        if (lhsHasOrder != rhsHasOrder) return lhsHasOrder;
        if (lhsHasOrder && lhs.path->sourceOrder != rhs.path->sourceOrder) {
            return lhs.path->sourceOrder < rhs.path->sourceOrder;
        }
        return lhs.fallbackOrder < rhs.fallbackOrder;
    });

    file << std::fixed << std::setprecision(6);
    for (const auto& entry : paths) {
        file << entry.station->id << ","
             << entry.path->toStationId << ","
             << static_cast<int>(entry.path->type) << ","
             << entry.path->speed << "\n";
    }
    
    return true;
}

bool TxtLoader::saveActions(const std::string& filePath, const MapData& mapData) const {
    std::ofstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file for write: " << filePath << std::endl;
        return false;
    }
    
    for (const auto& station : mapData.stations) {
        if (station.actions.empty()) continue;
        
        file << station.id << ",'";
        for (size_t i = 0; i < station.actions.size(); ++i) {
            if (i > 0) file << ",";
            file << "'" << static_cast<int>(station.actions[i].type) << ","
                    << station.actions[i].param << "'";
        }
        file << "'\n";
    }
    
    return true;
}

bool TxtLoader::saveCarports(const std::string& filePath, const MapData& mapData) const {
    std::ofstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file for write: " << filePath << std::endl;
        return false;
    }
    
    for (const auto& station : mapData.stations) {
        if (!station.carport) continue;
        
        for (const auto& action : station.carport->actions) {
            file << (station.carport->code.empty() ? station.carport->name : station.carport->code) << ","
                 << station.id << ","
                 << static_cast<int>(action.type) << ","
                 << action.param << ","
                 << station.carport->width << "\n";
        }
    }
    
    return true;
}

bool TxtLoader::saveCharges(const std::string& filePath, const MapData& mapData) const {
    std::ofstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file for write: " << filePath << std::endl;
        return false;
    }
    
    for (const auto& station : mapData.stations) {
        if (!station.charge) continue;
        
        file << station.id << ","
             << "'" << station.charge->chargerIp << "',"
             << "'" << join(station.charge->vehicleIps, ",") << "'\n";
    }
    
    return true;
}

bool TxtLoader::saveDetects(const std::string& filePath, const MapData& mapData) const {
    std::ofstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file for write: " << filePath << std::endl;
        return false;
    }
    
    for (const auto& station : mapData.stations) {
        if (!station.detect) continue;
        
        file << station.id << ",'";
        for (size_t i = 0; i < station.detect->modules.size(); ++i) {
            if (i > 0) file << ",";
            file << "'" << station.detect->modules[i].code << ","
                    << station.detect->modules[i].type << "'";
        }
        file << "'," << station.detect->request << ","
             << station.detect->actionType << ","
             << station.detect->cmd << "\n";
    }
    
    return true;
}

bool TxtLoader::saveConnects(const std::string& filePath, const MapData& mapData) const {
    std::ofstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file for write: " << filePath << std::endl;
        return false;
    }
    
    for (const auto& station : mapData.stations) {
        if (!station.connect) continue;
        
        file << station.id << ",'";
        for (size_t i = 0; i < station.connect->modules.size(); ++i) {
            if (i > 0) file << ",";
            file << "'" << station.connect->modules[i].code << ","
                    << station.connect->modules[i].type << "'";
        }
        file << "'," << station.connect->request << ","
             << station.connect->actionType << ","
             << station.connect->cmd << "\n";
    }
    
    return true;
}

bool TxtLoader::saveStops(const std::string& filePath, const MapData& mapData) const {
    std::ofstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file for write: " << filePath << std::endl;
        return false;
    }
    
    for (const auto& station : mapData.stations) {
        if (!station.stop) continue;
        
        file << station.id << ","
             << "'" << join(station.stop->vehicleIps, ",") << "'\n";
    }
    
    return true;
}

bool TxtLoader::saveWaits(const std::string& filePath, const MapData& mapData) const {
    std::ofstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file for write: " << filePath << std::endl;
        return false;
    }
    
    for (const auto& station : mapData.stations) {
        if (!station.wait) continue;
        
        file << station.id << "," << station.wait->walkRequest << "\n";
    }
    
    return true;
}

bool TxtLoader::savePortsToact(const std::string& filePath, const MapData& mapData) const {
    std::ofstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file for write: " << filePath << std::endl;
        return false;
    }
    
    for (const auto& station : mapData.stations) {
        for (const auto& link : station.linkedActions) {
            file << station.id << ","
                 << link.actionStationId << ","
                 << link.actionIndex << "\n";
        }
    }
    
    return true;
}

bool TxtLoader::saveAssociation(const std::string& filePath, const MapData& mapData) const {
    std::ofstream file(filePath);
    if (!file.is_open()) {
        std::cerr << "Cannot open file for write: " << filePath << std::endl;
        return false;
    }
    
    // 按 regionId 分组
    std::map<int, std::vector<int>> regionMembers;
    std::map<int, std::pair<std::string, ERegionType>> regionInfo;
    
    for (const auto& station : mapData.stations) {
        for (const auto& region : station.regions) {
            regionMembers[region.regionId].push_back(station.id);
            regionInfo[region.regionId] = {region.name, region.type};
        }
    }
    
    // 输出
    for (const auto& [regionId, members] : regionMembers) {
        const auto& info = regionInfo[regionId];
        
        std::vector<std::string> memberStrs;
        for (int memberId : members) {
            memberStrs.push_back(std::to_string(memberId));
        }
        
        file << regionId << ","
             << "'" << info.first << "',"
             << "'" << EnumHelper::regionTypeToString(info.second) << "',"
             << "'" << join(memberStrs, ",") << "'\n";
    }
    
    return true;
}

} // namespace forklift_nav
