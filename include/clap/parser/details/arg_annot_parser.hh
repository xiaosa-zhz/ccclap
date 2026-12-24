#pragma once
#ifndef CCCLAP_PARSER_DETAILS_ARGUMENT_ANNOTATION_PARSER_H
#define CCCLAP_PARSER_DETAILS_ARGUMENT_ANNOTATION_PARSER_H 1

#include <meta>
#include <algorithm>
#include <optional>
#include <flat_map>
#include <flat_set>
#include <vector>

#include <clap/annotations.hh>
#include <clap/util/i18n.hh>
#include <clap/util/casecvt.hh>

namespace clap::details {

struct parsing_environment {
    annotations::arg_naming_style_annot default_arg_style = {};
    annotations::env_var_naming_style_annot default_env_var_style = {};
    bool all_ignore_case = false;
};

namespace argument_annotation_parsers {

// Fallback parser that does nothing, used for annotations without specific parser.
struct noop_parser {
    consteval void do_parse(...) const noexcept {}
    consteval void do_pre_parsing(std::meta::info, const parsing_environment&) noexcept {}
    consteval void do_post_parsing(std::meta::info, const parsing_environment&) noexcept {}
};

struct arg_id_parser {
    struct named_args {
        std::vector<annotations::short_arg_annot> short_args;
        std::vector<annotations::long_arg_annot> long_args;
    };

    std::variant<std::monostate, annotations::positional_annot, named_args> args;

    consteval void do_parse(annotations::long_arg_annot annot, std::meta::info member, const parsing_environment& env) {
        auto& long_args = get_or_create_named(member).long_args;
        if (annot.from_member_name()) {
            // generete long name from member name
            std::string_view name = identifier_of(member);
            if (name.empty()) {
                throw std::meta::exception(
                    "long argument name cannot be generated from empty member name",
                    member);
            }
            // trim original name
            auto last_range = std::ranges::find_last_if(name, &ascii::is_alphanumeric<char>);
            if (last_range.empty()) {
                throw std::meta::exception(
                    std::format("long argument name cannot be generated from member name '{}' without alphanumeric characters", name),
                    member);
            }
            auto first = std::ranges::find_if(name, &ascii::is_alphanumeric<char>);
            name = std::string_view(first, last_range.begin() + 1);
            if (annot.long_name_style == style::unspecified) {
                annot.long_name_style = env.default_arg_style.naming_style;
            }
            annot = annot(casecvt::convert(name, annot.long_name_style), annot.hidden);
        }
        if (auto res = long_exists.insert({ annot.long_name, annot }); res.second) {
            long_args.push_back(annot);
        } else {
            auto it = res.first;
            if ((*it).second != annot) {
                throw std::meta::exception(
                    std::format("conflicting long argument configuration for member '{}': '{}'",
                        identifier_of(member), it->second.long_name),
                    member);
            }
        }
    }

    consteval void do_parse(annotations::short_arg_annot annot, std::meta::info member, const parsing_environment& env) {
        auto& short_args = get_or_create_named(member).short_args;
        if (annot.from_member_name()) {
            // generete short name from member name
            std::string_view name = identifier_of(member);
            if (name.empty()) {
                throw std::meta::exception(
                    "short argument name cannot be generated from empty member name",
                    member);
            }
            // look for the first alphanumeric character in the member name to use as short name
            auto it = std::ranges::find_if(name, &ascii::is_alphanumeric<char>);
            if (it == name.end()) {
                throw std::meta::exception(
                    std::format("short argument name cannot be generated from member name '{}' without alphanumeric characters", name),
                    member);
            }
            annot = annot(*it, annot.hidden);
        }
        if (auto res = short_exists.insert({ annot.short_name, annot }); res.second) {
            short_args.push_back(annot);
        } else {
            if (const auto& prev = res.first->second; prev != annot) {
                throw std::meta::exception(
                    std::format("conflicting short argument configuration for member '{}': '{}'",
                        identifier_of(member), prev.short_name),
                    member);
            }
        }
    }

    consteval void do_parse(annotations::named_arg_annot annot, std::meta::info member, const parsing_environment& env) {
        do_parse(annot.long_arg, member, env);
        do_parse(annot.short_arg, member, env);
    }

    consteval void do_parse(annotations::positional_annot annot, std::meta::info member, const parsing_environment& env) {
        auto& positional = get_or_create_positional(member);
        if (annot.from_member_position()) return;

        if (!positional.from_member_position() && positional.pos != annot.pos) {
            throw std::meta::exception(
                std::format("multiple positional annotations with different config for member '{}'", identifier_of(member)),
                member);
        }
        positional = annot;
    }

    consteval void do_pre_parsing(std::meta::info, const parsing_environment&) noexcept {}

    consteval void do_post_parsing(std::meta::info member, const parsing_environment&) {
        if (std::holds_alternative<std::monostate>(args)) {
            (void) get_or_create_positional(member);
        }
    }

    consteval std::optional<const named_args&> get_named() const noexcept {
        if (auto* named = std::get_if<named_args>(&args)) {
            return *named;
        }
        return std::nullopt;
    }

    consteval std::optional<named_args> get_named() && noexcept {
        if (auto* named = std::get_if<named_args>(&args)) {
            return std::move(*named);
        }
        return std::nullopt;
    }

    consteval std::optional<annotations::positional_annot> get_positional() noexcept {
        if (auto* positional = std::get_if<annotations::positional_annot>(&args)) {
            return *positional;
        }
        return std::nullopt;
    }

private:
    consteval named_args& get_or_create_named(std::meta::info member) {
        if (auto* named = std::get_if<named_args>(&args)) {
            return *named;
        }
        if (!std::holds_alternative<std::monostate>(args)) {
            throw std::meta::exception(
                "argument cannot be both positional and named",
                member);
        }
        return args.emplace<named_args>();
    }

    consteval annotations::positional_annot& get_or_create_positional(std::meta::info member) { 
        if (auto* positional = std::get_if<annotations::positional_annot>(&args)) {
            return *positional;
        }
        if (!std::holds_alternative<std::monostate>(args)) {
            throw std::meta::exception(
                "argument cannot be both positional and named",
                member);
        }
        return args.emplace<annotations::positional_annot>();
    }

    std::flat_map<char, annotations::short_arg_annot> short_exists;
    std::flat_map<std::string_view, annotations::long_arg_annot> long_exists;
};

// struct arg_count_parser {
//     consteval void do_parse(annotations::arg_count_annot annot, std::meta::info member, const parsing_environment&) {
//         // TODO: maybe consider use a unified arg handler model to do all of these
//     }

//     std::optional<annotations::arg_count_annot> arg_count;
// };

struct arg_action_parser {
    consteval void do_parse(annotations::arg_count_annot annot, std::meta::info member, const parsing_environment&) {
        // TODO
    }

    consteval void do_pre_parsing(std::meta::info, const parsing_environment&) noexcept {}
    consteval void do_post_parsing(std::meta::info, const parsing_environment&) noexcept {}

    std::meta::info action;
};

struct env_default_parser {
    consteval void do_parse(annotations::env_default_annot annot, std::meta::info member, const parsing_environment& env) {
        if (annot.from_member_name()) {
            // generate env var name from member name
            std::string_view name = identifier_of(member);
            if (name.empty()) {
                throw std::meta::exception(
                    "environment variable name cannot be generated from empty member name",
                    member);
            }
            // trim to alphanumeric boundaries
            auto last_range = std::ranges::find_last_if(name, &ascii::is_alphanumeric<char>);
            if (last_range.empty()) {
                throw std::meta::exception(
                    std::format("environment variable name cannot be generated from member name '{}' without alphanumeric characters", name),
                    member);
            }
            auto first = std::ranges::find_if(name, &ascii::is_alphanumeric<char>);
            name = std::string_view(first, last_range.begin() + 1);
            if (annot.env_var_style == style::unspecified) {
                annot.env_var_style = env.default_env_var_style.naming_style;
            }
            annot = annot(casecvt::convert(name, annot.env_var_style));
        }
        if (env_exists.insert(annot.env_var).second) {
            env_defaults.push_back(annot);
        }
    }

    consteval void do_pre_parsing(std::meta::info, const parsing_environment&) noexcept {}
    consteval void do_post_parsing(std::meta::info, const parsing_environment&) noexcept {}

    std::vector<annotations::env_default_annot> env_defaults;
private:
    std::flat_set<std::string_view> env_exists;
};

struct help_parser {
    consteval void do_parse(annotations::help_annot annot, std::meta::info member, const parsing_environment&) {
        if (annot.help_text != annotations::help_annot::default_help) {
            if (help_text != annotations::help_annot::default_help) {
                throw std::meta::exception(
                    std::format("multiple help annotations for member '{}'", identifier_of(member)),
                    member);
            }
            help_text = annot.help_text;
        }
    }

    consteval void do_pre_parsing(std::meta::info, const parsing_environment&) noexcept {}
    consteval void do_post_parsing(std::meta::info, const parsing_environment&) noexcept {}

    const char* help_text = annotations::help_annot::default_help;
};

struct flags_parser {
    consteval void do_parse(annotations::propagated_annot, std::meta::info, const parsing_environment&) noexcept {
        propagated = true;
    }
    consteval void do_parse(annotations::shadow_parent_annot, std::meta::info, const parsing_environment&) noexcept {
        shadows_parent = true;
    }
    consteval void do_parse(annotations::ignore_case_annot annot, std::meta::info, const parsing_environment&) noexcept {
        ignore_case = annot.ignore_case;
    }

    consteval void do_pre_parsing(std::meta::info, const parsing_environment& env) noexcept {
        ignore_case = env.all_ignore_case;
    }
    consteval void do_post_parsing(std::meta::info, const parsing_environment&) noexcept {}

    bool propagated = false;
    bool shadows_parent = false;
    bool ignore_case = false;
};

} // namespace clap::details::argument_annotation_parsers

template<typename... Parsers>
struct combined_argument_annotation_parser : Parsers... {
    consteval void parse(std::meta::info member) {
        using this_type = combined_argument_annotation_parser;
        ((static_cast<Parsers*>(this)->do_pre_parsing(member, env)), ...);
        for (auto annot : annotations_of(member)) {
            (this->*extract<void(this_type::*)(std::meta::info, const parsing_environment&)>(
                substitute(^^this_type::call_do_parse, { reflect_constant(annot) })
            ))(member, env);
        }
        ((static_cast<Parsers*>(this)->do_post_parsing(member, env)), ...);
    }

    parsing_environment env;

private:
    using Parsers::do_parse...;

    template<std::meta::info Annot>
    consteval void call_do_parse(std::meta::info member, const parsing_environment& env) {
        this->do_parse([:constant_of(Annot):], member, env);
    }
};

using argument_annotation_parser = [:
    substitute(^^combined_argument_annotation_parser,
        members_of(^^argument_annotation_parsers, std::meta::access_context::current()))
:];

} // namespace clap::details

#endif // !CCCLAP_PARSER_DETAILS_ARGUMENT_ANNOTATION_PARSER_H
