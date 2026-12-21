// An interface's methods and properties from introspection XML, for calls given plain values:
// their argument types say how to send them. gio parses the XML too, but its Rust API doesn't
// expose argument types.
use std::collections::HashMap;

use quick_xml::events::{BytesStart, Event};
use quick_xml::{Reader, XmlVersion};

/// One interface, as `Introspect` describes it.
#[derive(Debug, Default)]
pub struct Interface {
    /// Each method's input argument signatures, in order.
    methods: HashMap<String, Vec<String>>,
    properties: HashMap<String, Property>,
}

#[derive(Debug, PartialEq)]
pub struct Property {
    pub signature: String,
    pub writable: bool,
}

impl Interface {
    /// `name` from an object's introspection `xml`; `None` when the object doesn't have it.
    pub fn parse(xml: &str, name: &str) -> Result<Option<Self>, String> {
        let mut reader = Reader::from_str(xml);
        let mut found: Option<Self> = None;
        let mut method: Option<String> = None;
        loop {
            let event = reader.read_event().map_err(|e| format!("bad introspection XML: {e}"))?;
            let (element, empty) = match &event {
                Event::Start(e) => (e, false),
                Event::Empty(e) => (e, true),
                Event::End(e) if e.local_name().as_ref() == b"method" => {
                    method = None;
                    continue;
                }
                Event::End(e) if e.local_name().as_ref() == b"interface" && found.is_some() => {
                    break;
                }
                Event::Eof => break,
                _ => continue,
            };
            let entering = element.local_name().as_ref() == b"interface";
            if entering && found.is_none() && attribute(element, "name").as_deref() == Some(name) {
                found = Some(Self::default());
                if empty {
                    break;
                }
            } else if let Some(interface) = &mut found {
                method = interface.add(element, method.take());
                if empty && element.local_name().as_ref() == b"method" {
                    method = None;
                }
            }
        }
        Ok(found)
    }

    /// Takes in one element inside the interface; the method being read, after it.
    fn add(&mut self, element: &BytesStart, method: Option<String>) -> Option<String> {
        let get = |key| attribute(element, key);
        match element.local_name().as_ref() {
            b"method" => {
                let name = get("name")?;
                self.methods.insert(name.clone(), Vec::new());
                Some(name)
            }
            b"arg" if get("direction").as_deref() != Some("out") => {
                let inputs = self.methods.get_mut(method.as_ref()?)?;
                inputs.extend(get("type"));
                method
            }
            b"property" => {
                let (name, signature) = (get("name")?, get("type")?);
                let writable = get("access").is_some_and(|a| a.contains("write"));
                self.properties.insert(name, Property { signature, writable });
                None
            }
            _ => method,
        }
    }

    /// A method's input signatures.
    pub fn inputs(&self, method: &str) -> Option<&[String]> {
        self.methods.get(method).map(Vec::as_slice)
    }

    pub fn property(&self, name: &str) -> Option<&Property> {
        self.properties.get(name)
    }
}

fn attribute(element: &BytesStart, key: &str) -> Option<String> {
    let found = element.attributes().flatten().find(|a| a.key.as_ref() == key.as_bytes())?;
    found.normalized_value(XmlVersion::Implicit1_0).ok().map(|v| v.into_owned())
}

#[cfg(test)]
mod tests {
    use super::*;

    const XML: &str = r#"<node>
      <interface name="org.other"><method name="Add"/></interface>
      <interface name="org.test">
        <method name="Add">
          <arg name="a" type="i" direction="in"/><arg type="i"/><arg type="x" direction="out"/>
        </method>
        <method name="Ping"/>
        <signal name="Changed"><arg type="s"/></signal>
        <property name="Count" type="u" access="readwrite"/>
        <property name="Name" type="s" access="read"/>
      </interface>
      <node name="child"/>
    </node>"#;

    #[test]
    fn reads_inputs_and_properties_of_the_interface_asked_for() {
        let interface = Interface::parse(XML, "org.test").unwrap().unwrap();
        assert_eq!(interface.inputs("Add"), Some(&["i".to_owned(), "i".to_owned()][..]));
        assert_eq!(interface.inputs("Ping"), Some(&[][..]));
        assert_eq!(interface.inputs("Changed"), None);
        let count = Property { signature: "u".into(), writable: true };
        assert_eq!(interface.property("Count"), Some(&count));
        assert_eq!(interface.property("Name").map(|p| p.writable), Some(false));
    }

    #[test]
    fn a_self_closing_interface_is_empty() {
        let xml = r#"<node><interface name="org.test"/><interface name="org.x"><method name="Add"/></interface></node>"#;
        let interface = Interface::parse(xml, "org.test").unwrap().unwrap();
        assert_eq!(interface.inputs("Add"), None);
    }

    #[test]
    fn a_missing_interface_is_none() {
        assert!(Interface::parse(XML, "org.none").unwrap().is_none());
        assert!(Interface::parse("<node><", "org.test").is_err());
    }
}
