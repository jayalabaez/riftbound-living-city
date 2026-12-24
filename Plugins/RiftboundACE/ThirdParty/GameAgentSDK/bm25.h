// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cmath>
#include <unordered_map>
#include <string>
#include <vector>
#include <string>
#include <unordered_map>
#include <sstream>
#include <regex>
#include "index_interface.h"
#include <set>

#ifndef __BM25_H
#    define __BM25_H

namespace gcutils
{

    class bm25utility
    {
    public:
        static std::string remove_vn_tone(const std::string& s);
        static std::string remove_meaningless_char(const std::string& s);

        static const std::set<std::string_view> stopWords;
    };

    class BM25Text
    {
    public:
        std::unordered_map<std::string, size_t> m_tokenCountMap; // token -> count of token in searchText
        std::string                             m_searchText;    // text used for BM25 indexing/scoring
    public:
        // to be used during bm25 index building
        BM25Text(const std::string& searchText);

        // to be used when reading from index
        BM25Text(const std::string& searchText, std::unordered_map<std::string, size_t>& tokenCountMap, size_t numTokens)
            : m_searchText(searchText), m_tokenCountMap(tokenCountMap), m_numTokens(numTokens) {};

        size_t getDocTokenCount() const;

    private:
        size_t m_numTokens;
    };

    class BM25Document : public BM25Text
    {
    public:
        int         m_docId;
        std::string m_metadata;
        std::string m_id;
        std::string m_content;

    public:
        // searchText: text used for BM25 lexical search indexing
        // content: text stored and returned on retrieval
        BM25Document(const std::string& searchText, const std::string& content, const std::string& metadata, const std::string& id, int docId)
            : BM25Text(searchText), m_metadata(metadata), m_id(id), m_docId(docId), m_content(content) {}
        // Constructor for loading from disk
        BM25Document(const std::string& searchText, const std::string& content, const std::string& metadata, const std::string& id, std::unordered_map<std::string, size_t>& tokenCountMap, size_t numTokens, int docId)
            : BM25Text(searchText, tokenCountMap, numTokens), m_metadata(metadata), m_id(id), m_docId(docId), m_content(content) {}
    };

    class BM25 : public IndexInterface
    {
    private:
        const size_t m_magicNum[2] = {0xb0bcabfab, 0x10293847};

        bool                                    m_valid;
        double                                  m_avgLength; // hold the avg length of docs for a given collection
        size_t                                  m_numDocs;
        std::unordered_map<std::string, size_t> m_fqi_all; // f(qi) number of docs that contain term qi
        std::vector<BM25Document>               m_docs;

    public:
        static constexpr double s_constantK = 1.2;
        static constexpr double s_constantB = 0.75;

        BM25(const std::vector<BM25Document>& docs);
        BM25(const std::string& bm25IndexDirName);
        double score(const BM25Document& doc, const BM25Text& query) const;

        // true if the index was constructed successfully (magic / header check passed).
        bool IsValid() const
        {
            return m_valid;
        }

        bool retrieve(const std::string& query, int numResults, std::vector<searchResult_t>& results);

        // save vector store to disk. returns true on success, false on failure.
        bool saveToDisk(const std::string& bm25DirName) const;

    private:
        void   calcAvgLength();
        void   initFqiAll();
        double idf(const std::string& qi) const;
        size_t fqi(const std::string& tok, const BM25Document& doc) const;
    };

} // namespace gcutils
#endif // __BM25_H