package com.hiface.sdk.demo.search.uvc;

import java.util.List;
import java.util.Objects;

/**
 * Pure attachment-matching policy avoiding enumeration indices and permission-gated serial numbers.
 * Ambiguous matches require explicit device selection.
 *
 * 不依赖枚举下标及受权限限制序列号的纯设备匹配策略；匹配不唯一时须明确选择设备。
 */
final class UvcDeviceChoicePolicy {
    private UvcDeviceChoicePolicy() {
    }

    /**
     * Current attachment descriptor: address identifies an attachment, while VID/PID and product name
     * can rematch a unique model.
     *
     * 当前设备连接描述；地址定位一次连接，VID/PID 及产品名称可重新匹配唯一型号。
     */
    static final class Device {
        final String address, productName;
        final int vendorId, productId;

        Device(String address, int vendorId, int productId, String productName) {
            this.address = address;
            this.vendorId = vendorId;
            this.productId = productId;
            this.productName = productName;
        }

        boolean sameModel(Device other) {
            return vendorId == other.vendorId && productId == other.productId
                    && Objects.equals(productName, other.productName);
        }

        @Override
        public boolean equals(Object other) {
            if (!(other instanceof Device)) {
                return false;
            }
            Device device = (Device) other;
            return Objects.equals(address, device.address) && sameModel(device);
        }

        @Override
        public int hashCode() {
            return Objects.hash(address, vendorId, productId, productName);
        }
    }

    /** Retain an explicit attachment or unique original model; never substitute a different camera. */
    static int retainedPosition(List<Device> devices, Device previous) {
        if (previous == null) {
            return 0;
        }
        for (int i = 0; i < devices.size(); i++) {
            if (previous.equals(devices.get(i))) {
                return i + 1;
            }
        }
        int match = 0;
        for (int i = 0; i < devices.size(); i++) {
            if (!previous.sameModel(devices.get(i))) {
                continue;
            }
            if (match != 0) {
                return 0;
            }
            match = i + 1;
        }
        return match;
    }
}
