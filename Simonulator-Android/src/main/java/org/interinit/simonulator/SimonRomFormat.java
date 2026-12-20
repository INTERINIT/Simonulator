package org.interinit.simonulator;

final class SimonRomFormat {
    static final int BIOS_SIZE = 0x20000;
    static final int FLASH_SIZE = 0x100000;

    private static final int RESET_VECTOR = 0xfff0;
    // The onboard DOS volume starts one sector into the Flash image.
    private static final int FLASH_BOOT_SECTOR = 0x200;

    private SimonRomFormat() {}

    static boolean isBios(byte[] image) {
        if (image.length != BIOS_SIZE || !hasSignature(image, 0, "IBM BIOS")) return false;

        int resetOpcode = image[RESET_VECTOR] & 0xff;
        return resetOpcode == 0xea || resetOpcode == 0xe9 || resetOpcode == 0xeb;
    }

    static boolean isFlash(byte[] image) {
        if (image.length != FLASH_SIZE) return false;

        int boot = FLASH_BOOT_SECTOR;
        int jump = image[boot] & 0xff;
        return (hasSignature(image, 4, "VERSION") || hasSignature(image, boot + 3, "DLDOS"))
                && (jump == 0xeb || jump == 0xe9)
                && image[boot + 11] == 0 && image[boot + 12] == 2
                && image[boot + 510] == 0x55 && image[boot + 511] == (byte) 0xaa;
    }

    private static boolean hasSignature(byte[] image, int offset, String signature) {
        for (int i = 0; i < signature.length(); i++) {
            if (image[offset + i] != signature.charAt(i)) return false;
        }
        return true;
    }
}
