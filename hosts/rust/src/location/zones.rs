// tzdata's tables: the principal city of each zone from `zone1970.tab`, and links between zones
// (`Asia/Calcutta` to `Asia/Kolkata`) from `tzdata.zi`.

/// The (latitude, longitude) of `zone`'s principal city in the text of `zone1970.tab`.
pub fn coordinates(table: &str, zone: &str) -> Option<(f64, f64)> {
    table.lines().filter(|line| !line.starts_with('#')).find_map(|line| {
        let mut columns = line.split('\t');
        let (_countries, position, name) = (columns.next()?, columns.next()?, columns.next()?);
        if name == zone { iso6709(position) } else { None }
    })
}

/// The zone `zone` links to in the text of `tzdata.zi` (`L Asia/Kolkata Asia/Calcutta`).
pub fn link_target<'a>(zi: &'a str, zone: &str) -> Option<&'a str> {
    zi.lines().find_map(|line| {
        let mut words = line.split_whitespace();
        let (kind, target, name) = (words.next()?, words.next()?, words.next()?);
        (kind == "L" && name == zone).then_some(target)
    })
}

// `+5230+01322` or `-332750-0702354`: the latitude, then the longitude.
fn iso6709(position: &str) -> Option<(f64, f64)> {
    let split = 1 + position.get(1..)?.find(['+', '-'])?;
    let (latitude, longitude) = position.split_at(split);
    Some((angle(latitude, 2)?, angle(longitude, 3)?))
}

// A sign, `degree_digits` digits of degrees, two of minutes, and maybe two of seconds.
fn angle(text: &str, degree_digits: usize) -> Option<f64> {
    let sign = match text.as_bytes().first()? {
        b'+' => 1.0,
        b'-' => -1.0,
        _ => return None,
    };
    let digits = &text[1..];
    if !digits.bytes().all(|b| b.is_ascii_digit()) {
        return None;
    }
    let field = |at: usize, len: usize| digits.get(at..at + len)?.parse::<f64>().ok();
    let seconds = match digits.len().checked_sub(degree_digits)? {
        2 => 0.0,
        4 => field(degree_digits + 2, 2)?,
        _ => return None,
    };
    let minutes = field(degree_digits, 2)?;
    Some(sign * (field(0, degree_digits)? + minutes / 60.0 + seconds / 3600.0))
}

#[cfg(test)]
mod tests {
    use super::*;

    const TABLE: &str = "# tz zone descriptions\n\
        #codes\tcoordinates\tTZ\tcomments\n\
        DE,DK,NO,SE,SJ\t+5230+01322\tEurope/Berlin\tmost of Germany\n\
        CL\t-3327-07040\tAmerica/Santiago\tmost of Chile\n\
        IN\t+2232+08822\tAsia/Kolkata\n\
        US\t+404251-0740023\tAmerica/New_York\tEastern (most areas)\n";

    fn near(found: Option<(f64, f64)>, latitude: f64, longitude: f64) -> bool {
        found.is_some_and(|(a, b)| (a - latitude).abs() < 1e-3 && (b - longitude).abs() < 1e-3)
    }

    #[test]
    fn a_zone_has_its_city_in_degrees_with_signs_and_seconds() {
        assert!(near(coordinates(TABLE, "Europe/Berlin"), 52.5, 13.366_667));
        assert!(near(coordinates(TABLE, "America/Santiago"), -33.45, -70.666_667));
        assert!(near(coordinates(TABLE, "America/New_York"), 40.714_167, -74.006_389));
        assert_eq!(coordinates(TABLE, "Asia/Calcutta"), None);
        assert_eq!(coordinates(TABLE, "UTC"), None);
    }

    #[test]
    fn malformed_positions_are_none() {
        for position in ["", "+", "5230+01322", "+5230", "+52x0+01322", "+5230+0132", "+523+01322"]
        {
            assert_eq!(iso6709(position), None, "{position:?}");
        }
    }

    #[test]
    fn links_name_their_target() {
        let zi = "# version 2025b\nZ Asia/Kolkata 5:53:28 - LMT 1854 Jun 28\n\
            L Asia/Kolkata Asia/Calcutta\nL Etc/UTC UTC\n";
        assert_eq!(link_target(zi, "Asia/Calcutta"), Some("Asia/Kolkata"));
        assert_eq!(link_target(zi, "UTC"), Some("Etc/UTC"));
        assert_eq!(link_target(zi, "Asia/Kolkata"), None);
    }
}
