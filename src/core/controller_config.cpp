#include "core/controller_config.h"

#include "core/xml_text.h"

#include <tinyxml2.h>

#include <charconv>
#include <cstdio>
#include <cstring>

namespace tl {

using tinyxml2::XMLDocument;
using tinyxml2::XMLElement;

namespace {

std::string indexed(const char* prefix, int i) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%s_%d", prefix, i);
    return buf;
}

Guid guidAt(const XMLElement* parent, const char* name) {
    const XMLElement* e = parent ? parent->FirstChildElement(name) : nullptr;
    if (e && e->GetText())
        if (const auto g = Guid::parse(e->GetText()))
            return *g;
    return {};
}

// "channel_7" -> 7; -1 for anything else.
int channelIndex(const char* name) {
    constexpr std::string_view prefix = "channel_";
    const std::string_view n(name);
    if (n.substr(0, prefix.size()) != prefix)
        return -1;
    int i = -1;
    const auto [end, ec] = std::from_chars(n.data() + prefix.size(), n.data() + n.size(), i);
    if (ec != std::errc() || end != n.data() + n.size())
        return -1;
    return i;
}

template <std::size_t N>
void readSection(const XMLElement* sec, std::array<std::optional<Binding>, N>& out, std::array<std::optional<Binding>, N>* second,
                 bool hasInvert) {
    if (!sec)
        return;
    for (const XMLElement* ch = sec->FirstChildElement(); ch; ch = ch->NextSiblingElement()) {
        const int k = channelIndex(ch->Name());
        if (k < 0 || k >= static_cast<int>(N))
            continue;
        Binding b;
        b.device = guidAt(ch, "device_instance");
        b.inputChannel = xml::childInt(ch, "input_channel").value_or(0);
        b.digitalInput = xml::childInt(ch, "digital_input").value_or(0) != 0;
        if (hasInvert)
            b.invert = xml::childInt(ch, "invert_input").value_or(0) != 0;
        const auto uk = static_cast<std::size_t>(k);
        (second && out[uk] ? *second : out)[uk] = b;
    }
}

template <std::size_t N>
void writeSection(XMLElement* sec, const std::array<std::optional<Binding>, N>& in, bool hasInvert) {
    for (std::size_t k = 0; k < N; ++k) {
        if (!in[k])
            continue;
        XMLElement* ch = sec->InsertNewChildElement(indexed("channel", static_cast<int>(k)).c_str());
        ch->InsertNewChildElement("device_instance")->SetText(in[k]->device.toString().c_str());
        ch->InsertNewChildElement("input_channel")->SetText(in[k]->inputChannel);
        ch->InsertNewChildElement("digital_input")->SetText(in[k]->digitalInput ? 1 : 0);
        if (hasInvert)
            ch->InsertNewChildElement("invert_input")->SetText(in[k]->invert ? 1 : 0);
    }
}

} // namespace

std::optional<ControllerConfig> parseControllers(std::string_view text) {
    XMLDocument doc;
    if (doc.Parse(text.data(), text.size()) != tinyxml2::XML_SUCCESS)
        return std::nullopt;
    const XMLElement* root = doc.RootElement();
    if (!root || std::strcmp(root->Name(), "setup") != 0)
        return std::nullopt;

    ControllerConfig c;
    c.numDevices = xml::childInt(root, "num_devices").value_or(0);
    for (int i = 0; i < 4; ++i) {
        const auto ui = static_cast<std::size_t>(i);
        c.menuDevice[ui] = guidAt(root->FirstChildElement(indexed("menuController", i).c_str()), "menuDevice_instance");
        const XMLElement* vgp = root->FirstChildElement(indexed("vgp", i).c_str());
        if (!vgp)
            continue;
        readSection(vgp->FirstChildElement("digital"), c.pads[ui].digital, i == 0 ? &c.keyboard.digital : nullptr, false);
        readSection(vgp->FirstChildElement("analogue"), c.pads[ui].analogue, i == 0 ? &c.keyboard.analogue : nullptr, true);
    }
    c.oriSensor = guidAt(root, "OriSensor");
    c.inclinometer = guidAt(root, "Inclinometer");
    return c;
}

std::string controllersText(const ControllerConfig& c) {
    XMLDocument doc;
    XMLElement* root = doc.NewElement("setup");
    doc.InsertEndChild(root);
    root->InsertNewChildElement("num_devices")->SetText(c.numDevices);
    for (int i = 0; i < 4; ++i)
        root->InsertNewChildElement(indexed("menuController", i).c_str())
            ->InsertNewChildElement("menuDevice_instance")
            ->SetText(c.menuDevice[static_cast<std::size_t>(i)].toString().c_str());
    root->InsertNewChildElement("OriSensor")->SetText(c.oriSensor.toString().c_str());
    root->InsertNewChildElement("Inclinometer")->SetText(c.inclinometer.toString().c_str());
    for (int i = 0; i < 4; ++i) {
        const VirtualPad& pad = c.pads[static_cast<std::size_t>(i)];
        XMLElement* vgp = root->InsertNewChildElement(indexed("vgp", i).c_str());
        XMLElement* digital = vgp->InsertNewChildElement("digital");
        writeSection(digital, pad.digital, false);
        XMLElement* analogue = vgp->InsertNewChildElement("analogue");
        writeSection(analogue, pad.analogue, true);
        if (i == 0) {
            writeSection(digital, c.keyboard.digital, false);
            writeSection(analogue, c.keyboard.analogue, true);
        }
    }
    return xml::print(doc);
}

} // namespace tl
