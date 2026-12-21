// Shared runtime core for built-in services: `Backed`, `Feeds`, `Published`, `Setter`, `Slot`,
// generated `Table`s, `Source` primitives and errors.
pub(crate) mod backed;
pub(crate) mod error;
pub mod feeds;
pub(crate) mod list;
pub(crate) mod published;
pub(crate) mod schema;
pub(crate) mod setter;
pub(crate) mod slot;
pub(crate) mod source;
pub(crate) mod table;
