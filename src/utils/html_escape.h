#pragma once
// Escapes text for safe embedding in HTML element content or a quoted attribute.
// Header-only and templated so it works on Arduino String and std::string alike
// (the latter is what the host test uses).

template <class S>
inline S html_escape(const S& in) {
    S out;
    out.reserve(in.length() + 8);
    for (size_t i = 0; i < in.length(); i++) {
        char c = in[i];
        switch (c) {
            case '&':  out += "&amp;";  break;
            case '<':  out += "&lt;";   break;
            case '>':  out += "&gt;";   break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&#39;";  break;
            default:   out += c;
        }
    }
    return out;
}
