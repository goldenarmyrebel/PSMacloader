use anathema_xboot::boot_data::reserve_conventional_range;

const DS: usize = 48;

fn desc(ty: u32, start: u64, pages: u64) -> [u8; DS] {
    let mut d = [0u8; DS];
    d[0..4].copy_from_slice(&ty.to_le_bytes());
    d[8..16].copy_from_slice(&start.to_le_bytes());
    d[16..24].copy_from_slice(&start.to_le_bytes());
    d[24..32].copy_from_slice(&pages.to_le_bytes());
    d[32..40].copy_from_slice(&0xfu64.to_le_bytes());
    d
}

fn list(raw: &[u8], len: usize) -> Vec<(u32, u64, u64)> {
    (0..len / DS)
        .map(|i| {
            let o = i * DS;
            (
                u32::from_le_bytes(raw[o..o + 4].try_into().unwrap()),
                u64::from_le_bytes(raw[o + 8..o + 16].try_into().unwrap()),
                u64::from_le_bytes(raw[o + 24..o + 32].try_into().unwrap()),
            )
        })
        .collect()
}

#[test]
fn straddling_conventional_ram_is_split_in_three() {
    let mut raw = vec![0u8; DS * 8];
    raw[..DS].copy_from_slice(&desc(3, 0x0, 0x100));
    raw[DS..2 * DS].copy_from_slice(&desc(7, 0x100000, 0x80000)); // 1 MiB .. 2 GiB+1 MiB
    raw[2 * DS..3 * DS].copy_from_slice(&desc(4, 0x8010_0000, 16));
    let len = reserve_conventional_range(&mut raw, 3 * DS, DS, 0x0100_0000, 0x4000_0000).unwrap();
    let got = list(&raw, len);
    assert_eq!(got.len(), 5);
    assert_eq!(got[0], (3, 0, 0x100));
    assert_eq!(got[1], (7, 0x100000, 0xf00));
    assert_eq!(got[2], (0, 0x0100_0000, 0x3f000));
    assert_eq!(got[3], (7, 0x4000_0000, 0x80000 - 0xf00 - 0x3f000));
    assert_eq!(got[4], (4, 0x8010_0000, 16));
    assert_eq!(&raw[DS + 32..DS + 40], &0xfu64.to_le_bytes()); // attributes kept
}

#[test]
fn other_types_and_outside_ranges_are_untouched() {
    let mut raw = vec![0u8; DS * 4];
    raw[..DS].copy_from_slice(&desc(4, 0x0200_0000, 16)); // boot services data inside the hole stays
    raw[DS..2 * DS].copy_from_slice(&desc(7, 0x5000_0000, 16));
    let before = raw.clone();
    let len = reserve_conventional_range(&mut raw, 2 * DS, DS, 0x0100_0000, 0x4000_0000).unwrap();
    assert_eq!(len, 2 * DS);
    assert_eq!(raw, before);
}

#[test]
fn no_room_changes_nothing() {
    let mut raw = vec![0u8; DS];
    raw.copy_from_slice(&desc(7, 0x0, 0x100000));
    let before = raw.clone();
    assert!(reserve_conventional_range(&mut raw, DS, DS, 0x0100_0000, 0x4000_0000).is_none());
    assert_eq!(raw, before);
}
