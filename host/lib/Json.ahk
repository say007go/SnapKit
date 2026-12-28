; Minimal, zero-dependency JSON parser & serializer for AutoHotkey v2
class Json {
    static Stringify(val) {
        if IsObject(val) {
            if val is Array {
                out := "["
                for i, item in val {
                    if i > 1
                        out .= ","
                    out .= Json.Stringify(item)
                }
                return out "]"
            }
            if val is Map {
                out := "{"
                first := true
                for k, v in val {
                    if !first
                        out .= ","
                    first := false
                    out .= Json._escapeStr(String(k)) ":" Json.Stringify(v)
                }
                return out "}"
            }
            if val is Json.Bool {
                return val.value ? "true" : "false"
            }
            if val is Json.Null {
                return "null"
            }
            ; Plain object via OwnProps
            out := "{"
            first := true
            for k, v in val.OwnProps() {
                if !first
                    out .= ","
                first := false
                out .= Json._escapeStr(String(k)) ":" Json.Stringify(v)
            }
            return out "}"
        }
        if val is Number
            return String(val)
        return Json._escapeStr(String(val))
    }

    static Parse(str) {
        pos := 1
        len := StrLen(str)
        return Json._parseValue(str, &pos, len)
    }

    static _skipWs(str, &pos, len) {
        while pos <= len {
            ch := SubStr(str, pos, 1)
            if ch = " " || ch = "`t" || ch = "`r" || ch = "`n"
                pos += 1
            else
                break
        }
    }

    static _parseValue(str, &pos, len) {
        Json._skipWs(str, &pos, len)
        if pos > len
            throw ValueError("Unexpected end of JSON")
        ch := SubStr(str, pos, 1)
        if ch = "{"
            return Json._parseObject(str, &pos, len)
        if ch = "["
            return Json._parseArray(str, &pos, len)
        if ch = '"'
            return Json._parseString(str, &pos, len)
        if SubStr(str, pos, 4) = "true" {
            pos += 4
            return true
        }
        if SubStr(str, pos, 5) = "false" {
            pos += 5
            return false
        }
        if SubStr(str, pos, 4) = "null" {
            pos += 4
            return ""
        }
        return Json._parseNumber(str, &pos, len)
    }

    static _parseObject(str, &pos, len) {
        pos += 1 ; skip {
        obj := Map()
        Json._skipWs(str, &pos, len)
        if pos <= len && SubStr(str, pos, 1) = "}" {
            pos += 1
            return obj
        }
        loop {
            Json._skipWs(str, &pos, len)
            key := Json._parseString(str, &pos, len)
            Json._skipWs(str, &pos, len)
            if SubStr(str, pos, 1) != ":"
                throw ValueError("Expected ':' at position " pos)
            pos += 1
            val := Json._parseValue(str, &pos, len)
            obj[key] := val
            Json._skipWs(str, &pos, len)
            ch := SubStr(str, pos, 1)
            if ch = "}" {
                pos += 1
                return obj
            }
            if ch != ","
                throw ValueError("Expected ',' or '}' at position " pos)
            pos += 1
        }
    }

    static _parseArray(str, &pos, len) {
        pos += 1 ; skip [
        arr := []
        Json._skipWs(str, &pos, len)
        if pos <= len && SubStr(str, pos, 1) = "]" {
            pos += 1
            return arr
        }
        loop {
            arr.Push(Json._parseValue(str, &pos, len))
            Json._skipWs(str, &pos, len)
            ch := SubStr(str, pos, 1)
            if ch = "]" {
                pos += 1
                return arr
            }
            if ch != ","
                throw ValueError("Expected ',' or ']' at position " pos)
            pos += 1
        }
    }

    static _parseString(str, &pos, len) {
        if SubStr(str, pos, 1) != '"'
            throw ValueError('Expected quote at position ' pos)
        pos += 1
        out := ""
        while pos <= len {
            ch := SubStr(str, pos, 1)
            pos += 1
            if ch = '"'
                return out
            if ch = "\" {
                if pos > len
                    throw ValueError("Unterminated escape")
                esc := SubStr(str, pos, 1)
                pos += 1
                switch esc {
                    case '"', "\", "/": out .= esc
                    case "b": out .= "`b"
                    case "f": out .= "`f"
                    case "n": out .= "`n"
                    case "r": out .= "`r"
                    case "t": out .= "`t"
                    case "u":
                        hex := SubStr(str, pos, 4)
                        pos += 4
                        out .= Chr(Integer("0x" hex))
                    default: out .= esc
                }
            } else {
                out .= ch
            }
        }
        throw ValueError("Unterminated string")
    }

    static _parseNumber(str, &pos, len) {
        start := pos
        while pos <= len {
            ch := SubStr(str, pos, 1)
            if InStr("0123456789+-eE.", ch)
                pos += 1
            else
                break
        }
        token := SubStr(str, start, pos - start)
        return InStr(token, ".") || InStr(token, "e") || InStr(token, "E")
            ? Float(token)
            : Integer(token)
    }

    static _escapeStr(s) {
        s := StrReplace(s, "\", "\\")
        s := StrReplace(s, '"', '\"')
        s := StrReplace(s, "`r", "\r")
        s := StrReplace(s, "`n", "\n")
        s := StrReplace(s, "`t", "\t")
        return '"' s '"'
    }

    class Bool {
        __New(v) => this.value := !!v
    }
    class Null {
    }
}
