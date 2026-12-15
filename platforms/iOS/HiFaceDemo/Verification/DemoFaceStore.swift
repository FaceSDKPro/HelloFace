import Foundation
import HiFace
import Security

/// Demo 1:1 reference storage; HF1, Face ID, and selection remain only in the local Keychain.
///
/// Demo 的 1:1 参考存储。HF1、Face ID 及当前选择都只保存在本机 Keychain。
enum DemoFaceStore {
    // HF1 contains no model identity; isolate references and selection by feature space while preserving
    // old spaces.
    //
    // HF1 不携带模型身份；参考特征与选择都按空间隔离，保留旧空间的数据。
    private static let service = "com.hiface.demo.face-feature.\(FaceFeatureFormat.featureSpaceID)"
    private static let selectionService = "\(service).selection"
    private static let selectionAccount = "selected-face-id"

    /// Validate and upsert this-device-only Keychain feature data, then remember the selected reference.
    /// Feature and selection are separate writes: a propagated selection error does not roll back an
    /// already completed feature update.
    ///
    /// 校验并新增/更新仅本设备 Keychain 特征，再保存当前基准选择；两者是独立写入，选择写入错误不会回滚已完成特征更新。
    static func save(feature: String, faceID rawFaceID: String) throws -> String {
        let faceID = try validatedFaceID(rawFaceID)
        guard isValidFeature(feature), let data = feature.data(using: .utf8) else {
            throw StoreError.invalidFeature
        }

        let identity = identityQuery(faceID: faceID)
        var addition = identity
        addition[kSecValueData as String] = data
        addition[kSecAttrAccessible as String] = kSecAttrAccessibleWhenUnlockedThisDeviceOnly
        let status = SecItemAdd(addition as CFDictionary, nil)
        if status == errSecDuplicateItem {
            try check(SecItemUpdate(
                identity as CFDictionary,
                [
                    kSecValueData as String: data,
                    // Reassert access policy when updating features so an existing same-name record cannot retain weaker
                    // attributes.
                    //
                    // 更新特征时同时重申访问策略，避免同名记录保留更宽松的属性。
                    kSecAttrAccessible as String: kSecAttrAccessibleWhenUnlockedThisDeviceOnly
                ] as CFDictionary
            ))
        } else {
            try check(status)
        }
        try storeSelectedFaceID(faceID)
        return faceID
    }

    /// Return nil only for a missing ID. Unreadable, malformed, or invalid Keychain feature data throws,
    /// so a storage failure cannot silently become an absent reference.
    ///
    /// 仅 ID 不存在时返回 nil；Keychain 特征不可读、格式损坏或无效时抛错，避免存储失败静默变为基准缺失。
    static func feature(for rawFaceID: String) throws -> String? {
        let faceID = try validatedFaceID(rawFaceID)
        var query = identityQuery(faceID: faceID)
        query[kSecReturnData as String] = true
        query[kSecMatchLimit as String] = kSecMatchLimitOne
        var result: CFTypeRef?
        let status = SecItemCopyMatching(query as CFDictionary, &result)
        if status == errSecItemNotFound { return nil }
        try check(status)
        guard let data = result as? Data,
              let feature = String(data: data, encoding: .utf8),
              isValidFeature(feature) else {
            throw StoreError.invalidFeature
        }
        return feature
    }

    /// List Keychain account names for the reference carousel without loading HF1 values. Return an empty
    /// list only when no matching records exist; other storage errors propagate.
    ///
    /// 仅列出 Keychain 账户名供基准列表使用，不加载 HF1；只有无匹配记录时返回空列表，其余存储错误继续抛出。
    static func faceIDs() throws -> [String] {
        var query = baseQuery
        query[kSecReturnAttributes as String] = true
        query[kSecMatchLimit as String] = kSecMatchLimitAll
        var result: CFTypeRef?
        let status = SecItemCopyMatching(query as CFDictionary, &result)
        if status == errSecItemNotFound { return [] }
        try check(status)
        let attributes: [[String: Any]]
        if let values = result as? [[String: Any]] {
            attributes = values
        } else if let value = result as? [String: Any] {
            attributes = [value]
        } else {
            throw StoreError.invalidResult
        }
        // Replacing a portrait keeps the original enrollment date and position.
        let created = kSecAttrCreationDate as String
        return attributes.sorted {
            ($0[created] as? Date ?? .distantPast) > ($1[created] as? Date ?? .distantPast)
        }.compactMap { $0[kSecAttrAccount as String] as? String }
    }

    /// Delete the explicit reference ID. Its convenience selection pointer is cleared best-effort and
    /// repaired by later selection reads if unreadable, so pointer damage cannot block deletion.
    ///
    /// 删除明确指定基准 ID；便捷选择指针尽力清除，不可读时由后续选择读取修复，指针损坏不能阻止删除。
    static func delete(faceID rawFaceID: String) throws {
        let faceID = try validatedFaceID(rawFaceID)
        let status = SecItemDelete(identityQuery(faceID: faceID) as CFDictionary)
        if status != errSecItemNotFound { try check(status) }
        // Selection is a convenience pointer. A stale or unreadable pointer must not prevent explicit deletion;
        // selectedFaceID(among:) repairs it on the next read.
        //
        // 当前选择只是便捷指针；它损坏时不能阻止用户明确删除，下次读取会自动修复。
        if (try? storedSelectedFaceID()) == faceID { try? clearSelectedFaceID() }
    }

    static func select(faceID rawFaceID: String) throws {
        let faceID = try validatedFaceID(rawFaceID)
        guard try feature(for: faceID) != nil else { throw StoreError.missingFaceID(faceID) }
        try storeSelectedFaceID(faceID)
    }

    /// Reuse this round's identity list instead of rescanning Keychain on screen refresh.
    ///
    /// 复用本轮读取的身份列表，避免刷新页面时再次扫描 Keychain。
    static func selectedFaceID(among available: [String]) throws -> String? {
        guard !available.isEmpty else {
            try clearSelectedFaceID()
            return nil
        }
        if let selected = try storedSelectedFaceID(), available.contains(selected) {
            return selected
        }
        let selected = available[0]
        try storeSelectedFaceID(selected)
        return selected
    }

    private static var baseQuery: [String: Any] {
        [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service
        ]
    }

    private static func identityQuery(faceID: String) -> [String: Any] {
        var query = baseQuery
        query[kSecAttrAccount as String] = faceID
        return query
    }

    private static var selectionQuery: [String: Any] {
        [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: selectionService,
            kSecAttrAccount as String: selectionAccount
        ]
    }

    private static func storeSelectedFaceID(_ faceID: String) throws {
        guard let data = faceID.data(using: .utf8) else { throw StoreError.invalidFaceID }
        var addition = selectionQuery
        addition[kSecValueData as String] = data
        addition[kSecAttrAccessible as String] = kSecAttrAccessibleWhenUnlockedThisDeviceOnly
        let status = SecItemAdd(addition as CFDictionary, nil)
        if status == errSecDuplicateItem {
            try check(SecItemUpdate(
                selectionQuery as CFDictionary,
                [
                    kSecValueData as String: data,
                    kSecAttrAccessible as String: kSecAttrAccessibleWhenUnlockedThisDeviceOnly
                ] as CFDictionary
            ))
        } else {
            try check(status)
        }
    }

    private static func storedSelectedFaceID() throws -> String? {
        var query = selectionQuery
        query[kSecReturnData as String] = true
        query[kSecMatchLimit as String] = kSecMatchLimitOne
        var result: CFTypeRef?
        let status = SecItemCopyMatching(query as CFDictionary, &result)
        if status == errSecItemNotFound { return nil }
        try check(status)
        guard let data = result as? Data, let value = String(data: data, encoding: .utf8) else {
            throw StoreError.invalidResult
        }
        return try validatedFaceID(value)
    }

    private static func clearSelectedFaceID() throws {
        let status = SecItemDelete(selectionQuery as CFDictionary)
        if status != errSecItemNotFound { try check(status) }
    }

    static func isValidFeature(_ feature: String) -> Bool {
        // Check the stored HF1 text against the SDK format. The SDK decodes the feature during comparison.
        //
        // 使用钥匙串中的参考特征前先按 SDK 的 HF1 文本格式校验，比对时由 SDK 解码特征。
        let bytes = feature.utf8
        let prefix = FaceFeatureFormat.prefix.utf8
        guard bytes.count == FaceFeatureFormat.textLength, bytes.starts(with: prefix) else { return false }
        return bytes.dropFirst(prefix.count).allSatisfy { byte in
            (65...90).contains(byte) || (97...122).contains(byte) ||
                (48...57).contains(byte) || byte == 45 || byte == 95
        }
    }

    private static func validatedFaceID(_ value: String) throws -> String {
        let result = value.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !result.isEmpty, !result.contains("\0"), result.lengthOfBytes(using: .utf8) <= 255 else {
            throw StoreError.invalidFaceID
        }
        return result
    }

    private static func check(_ status: OSStatus) throws {
        guard status == errSecSuccess else { throw StoreError.keychain(status) }
    }
}

/// Reference-store validation and Keychain failures surfaced as localized integration errors; storage
/// failure must not masquerade as an empty successful store.
///
/// 本地化展示的参考库校验与 Keychain 错误；存储失败不能伪装为空库成功。
private enum StoreError: LocalizedError {
    case invalidFaceID
    case invalidFeature
    case invalidResult
    case missingFaceID(String)
    case keychain(OSStatus)

    var errorDescription: String? {
        switch self {
        case .invalidFaceID:
            DemoL10n.text("Face ID 必填，最多 255 UTF-8 字节")
        case .invalidFeature:
            DemoL10n.text("参考人脸特征无效")
        case .invalidResult:
            DemoL10n.text("Keychain 返回了无法识别的数据")
        case .missingFaceID(let faceID):
            DemoL10n.text("找不到参考身份 {0}", [String(describing: faceID)])
        case .keychain(let status):
            SecCopyErrorMessageString(status, nil) as String? ?? DemoL10n.text("Keychain 错误（{0}）", [String(describing: status)])
        }
    }
}
