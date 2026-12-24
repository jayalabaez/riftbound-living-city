// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#include "bm25.h"
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <iostream>
#include <string>
#include <fstream>
#include <vector>
#include <queue>

namespace fs = std::filesystem;

namespace gcutils
{

    const std::set<std::string_view> bm25utility::stopWords = {
        "a", "about", "above", "after", "again", "against", "all", "am", "an", "and", "any",
        "are", "aren't", "as", "at", "be", "because", "been", "before", "being", "below",
        "between", "both", "but", "by", "can't", "cannot", "could", "couldn't", "did", "didn't",
        "do", "does", "doesn't", "doing", "don't", "down", "during", "each", "few", "for", "from",
        "further", "had", "hadn't", "has", "hasn't", "have", "haven't", "having", "he", "he'd",
        "he'll", "he's", "her", "here", "here's", "hers", "herself", "him", "himself", "his",
        "how", "how's", "i", "i'd", "i'll", "i'm", "i've", "if", "in", "into", "is", "isn't",
        "it", "it's", "its", "itself", "let's", "me", "more", "most", "mustn't", "my", "myself",
        "no", "nor", "not", "of", "off", "on", "once", "only", "or", "other", "ought", "our",
        "ours", "ourselves", "out", "over", "own", "same", "shan't", "she", "she'd", "she'll",
        "she's", "should", "shouldn't", "so", "some", "such", "than", "that", "that's", "the",
        "their", "theirs", "them", "themselves", "then", "there", "there's", "these", "they",
        "they'd", "they'll", "they're", "they've", "this", "those", "through", "to", "too",
        "under", "until", "up", "very", "was", "wasn't", "we", "we'd", "we'll", "we're", "we've",
        "were", "weren't", "what", "what's", "when", "when's", "where", "where's", "which", "while",
        "who", "who's", "whom", "why", "why's", "with", "won't", "would", "wouldn't", "you", "you'd",
        "you'll", "you're", "you've", "your", "yours", "yourself", "yourselves"};

    std::string bm25utility::remove_vn_tone(const std::string& s)
    {
        std::string res{s};
        res = std::regex_replace(res, std::regex("à|á|ạ|ả|ã|â|ầ|ấ|ậ|ẩ|ẫ|ă|ằ|ắ|ặ|ẳ|ẵ|/g"), "a");
        res = std::regex_replace(res, std::regex("è|é|ẹ|ẻ|ẽ|ê|ề|ế|ệ|ể|ễ|/g"), "e");
        res = std::regex_replace(res, std::regex("ì|í|ị|ỉ|ĩ|/g"), "i");
        res = std::regex_replace(res, std::regex("ò|ó|ọ|ỏ|õ|ô|ồ|ố|ộ|ổ|ỗ|ơ|ờ|ớ|ợ|ở|ỡ|/g"), "o");
        res = std::regex_replace(res, std::regex("ù|ú|ụ|ủ|ũ|ư|ừ|ứ|ự|ử|ữ|/g"), "u");
        res = std::regex_replace(res, std::regex("ỳ|ý|ỵ|ỷ|ỹ|/g"), "y");
        res = std::regex_replace(res, std::regex("đ|/g"), "d");
        return res;
    }

    std::string bm25utility::remove_meaningless_char(const std::string& s)
    {
        std::string res{s};
        res = std::regex_replace(res, std::regex("-|\\[|\\]|\\(|\\)|\\{|\\}|\\?|\\.|\\,|\\`|\\!|\\/|\\'|/g"), " ");
        return res;
    }


    BM25Text::BM25Text(const std::string& searchText)
        : m_searchText(searchText)
    {
        std::string        sanitizedString = bm25utility::remove_meaningless_char(searchText);
        std::istringstream ss{sanitizedString};
        m_numTokens = 0;
        for (std::string tok; ss >> tok;)
        {
            // remove punctuation
            tok = std::regex_replace(tok, std::regex("[,:.?!;#-]|\""), "");
            // remove apostrophe+s i.e. 's
            tok = std::regex_replace(tok, std::regex("'s"), "");
            // lower case
            std::transform(tok.begin(), tok.end(), tok.begin(), ::tolower);
            // just do a super-simple stemming tokenizer
            tok = std::regex_replace(tok, std::regex("(ing|tion|s|es)$"), "");
            // skip stop words
            if (bm25utility::stopWords.count(tok) != 0)
            {
                continue;
            }

            ++m_tokenCountMap[tok];
            ++m_numTokens;
        }
    }

    size_t BM25Text::getDocTokenCount() const
    {
        return m_numTokens;
    }


    BM25::BM25(const std::vector<BM25Document>& docs)
        : IndexInterface(INDEX_INTERFACE_LEXICAL_SEARCH), m_valid(true), m_avgLength(0.0), m_numDocs(docs.size()), m_docs(docs)
    {
        calcAvgLength();
        initFqiAll();
    }

    BM25::BM25(const std::string& bm25IndexDirName)
        : IndexInterface(INDEX_INTERFACE_LEXICAL_SEARCH), m_valid(true), m_docs(), m_fqi_all(), m_avgLength(0.0), m_numDocs(0)
    {
        std::string   bm25IndexDocStoreName = (fs::path(bm25IndexDirName) / fs::path("index.bin")).string();
        std::ifstream ifs(bm25IndexDocStoreName, std::ios::in | std::ios::binary);

        if (ifs.fail() or ifs.eof())
        {
            std::cerr << "error reading bm25 index " << bm25IndexDirName << "\n";
            return;
        }

        // read magic num first
        size_t magicNum[2];
        ifs.read((char*)&magicNum, sizeof(magicNum));
        if (magicNum[0] != m_magicNum[0] || magicNum[1] != m_magicNum[1])
        {
            std::cerr << "magicnum read failure. bm25 index at " + bm25IndexDirName + " corrupted!";
            m_valid = false;
        }

        ifs.read((char*)&m_numDocs, sizeof(m_numDocs));
        ifs.read((char*)&m_avgLength, sizeof(m_avgLength));

        // std::cout << "reading " << m_numDocs << " docs, with avg length " << m_avgLength << "\n";

        // de-serialize the unordered_map in m_fqi_all, item by item, key followed by val
        // first write the number of items in the map
        size_t numTotalTokens;
        ifs.read((char*)&numTotalTokens, sizeof(numTotalTokens));
        // and then the map itself
        while (numTotalTokens > 0)
        {
            size_t keyLen = 0;
            ifs.read((char*)&keyLen, sizeof(size_t));
            char* keyStr = new char[keyLen + 1];
            ifs.read((char*)keyStr, keyLen + 1); // key
            size_t tokenCount = 0;
            ifs.read((char*)&tokenCount, sizeof(size_t)); // val
            m_fqi_all[std::string(keyStr, keyLen)] = tokenCount;
            delete[] keyStr;
            numTotalTokens--;
        }
        // next, serialize docs
        // here also, first the number of docs, followed by the docs
        ifs.read((char*)&m_numDocs, sizeof(size_t));
        size_t numDocs = m_numDocs;
        while (numDocs > 0)
        {
            // num tokens
            size_t numDocTokens = 0;
            ifs.read((char*)&numDocTokens, sizeof(numDocTokens));
            // searchText (used for BM25 indexing/scoring)
            size_t searchTextLength = 0;
            ifs.read((char*)&searchTextLength, sizeof(searchTextLength));
            char* searchTextData = new char[searchTextLength + 1];
            ifs.read((char*)searchTextData, searchTextLength + 1);
            std::string searchText = std::string(searchTextData, searchTextLength);
            delete[] searchTextData;
            // content (stored and returned in results)
            size_t contentLength = 0;
            ifs.read((char*)&contentLength, sizeof(contentLength));
            char* contentData = new char[contentLength + 1];
            ifs.read((char*)contentData, contentLength + 1);
            std::string content = std::string(contentData, contentLength);
            delete[] contentData;
            // metadata
            size_t metadataLength = 0;
            ifs.read((char*)&metadataLength, sizeof(metadataLength));
            char* metadataData = new char[metadataLength + 1];
            ifs.read((char*)metadataData, metadataLength + 1);
            std::string metadata = std::string(metadataData, metadataLength);
            delete[] metadataData;
            // id string
            size_t idLength = 0;
            ifs.read((char*)&idLength, sizeof(idLength));
            char* idData = new char[idLength + 1];
            ifs.read((char*)idData, idLength + 1);
            std::string id = std::string(idData, idLength);
            delete[] idData;
            // doc id
            int docId = 0;
            ifs.read((char*)&docId, sizeof(docId));
            // token count map
            size_t numItemsInTokenDict = 0;
            ifs.read((char*)&numItemsInTokenDict, sizeof(numItemsInTokenDict));
            std::unordered_map<std::string, size_t> tokenCountMap;
            while (numItemsInTokenDict > 0)
            {
                size_t keyLen = 0;
                ifs.read((char*)&keyLen, sizeof(size_t));
                char* keyData = new char[keyLen + 1];
                ifs.read((char*)keyData, keyLen + 1);
                size_t tokenCount = 0;
                ifs.read((char*)&tokenCount, sizeof(size_t));
                tokenCountMap[std::string(keyData, keyLen)] = tokenCount;
                delete[] keyData;
                numItemsInTokenDict--;
            }

            BM25Document doc(searchText, content, metadata, id, tokenCountMap, numDocTokens, docId);
            m_docs.push_back(doc);
            numDocs--;
        }
        ifs.close();
    }

    void BM25::calcAvgLength()
    {
        for (const auto& doc : m_docs)
        {
            m_avgLength += doc.getDocTokenCount();
        }
        m_avgLength /= m_numDocs;
    }

    // collect frqeuencies of all tokens across our doc collection
    void BM25::initFqiAll()
    {
        for (auto& doc : m_docs)
        {
            for (auto& tok : doc.m_tokenCountMap)
            {
                ++m_fqi_all[tok.first]; // increase the number of doc that contains tok
            }
        }
    }

    double BM25::idf(const std::string& tok) const
    {
        const auto it      = m_fqi_all.find(tok);
        size_t     fqi_val = 0;
        if (it != m_fqi_all.end())
        {
            fqi_val = it->second;
        }
        return log(1 + (m_numDocs - fqi_val + 0.5) / (fqi_val + 0.5));
    }

    size_t BM25::fqi(const std::string& tok, const BM25Document& doc) const
    {
        auto it = doc.m_tokenCountMap.find(tok);
        if (it != doc.m_tokenCountMap.end())
        {
            return it->second;
        }
        else
        {
            return 0;
        }
    }

    double BM25::score(const BM25Document& doc, const BM25Text& query) const
    {
        double ans = 0.0;
        for (const auto& it : query.m_tokenCountMap)
        {
            std::string tok    = it.first;
            auto        fqiVal = fqi(tok, doc);
            ans += idf(tok) * (fqiVal * (s_constantK + 1)) / (fqiVal + s_constantK * (1 - s_constantB + s_constantB * doc.getDocTokenCount() / m_avgLength));
        }
        return ans;
    }

    bool BM25::retrieve(const std::string& query, int numResults, std::vector<searchResult_t>& results)
    {
        BM25Text queryText(query);

        using docInfo_t  = searchResult_t;
        auto compareFunc = [](docInfo_t& a, docInfo_t& b)
        {
            return a.getDistance() < b.getDistance();
        };
        std::priority_queue<docInfo_t, std::vector<docInfo_t>, decltype(compareFunc)> pqueue(compareFunc);
        for (auto& doc : m_docs)
        {
            auto docScore = static_cast<float>(score(doc, queryText));
            // std::cout << "score " << docScore << " for " << doc.m_metadata << "\n";
            docInfo_t result(doc.m_content, doc.m_metadata, doc.m_id, static_cast<uint32_t>(doc.getDocTokenCount()), docScore, doc.m_docId);
            pqueue.push(result);
        }

        for (int resultIndex = 0; resultIndex < numResults; resultIndex++)
        {
            if (!pqueue.empty())
            {
                // pop the top element and push its docId into the results vector
                auto& elt = pqueue.top();
                results.push_back(elt);
                // pop after the reference to current top has been used above
                pqueue.pop();
            }
        }
        return true;
    }

    bool BM25::saveToDisk(const std::string& bm25IndexDirName) const
    {
        std::string   bm25IndexDocStoreName = (fs::path(bm25IndexDirName) / fs::path("index.bin")).string();
        std::ofstream ofs(bm25IndexDocStoreName, std::ios::out | std::ios::binary);


        // std::cout << "*****writing " << m_numDocs << " docs, with avg length " << m_avgLength << "\n";

        // write out the top level info first
        ofs.write((char*)&m_magicNum, sizeof(m_magicNum));
        ofs.write((char*)&m_numDocs, sizeof(m_numDocs));
        ofs.write((char*)&m_avgLength, sizeof(m_avgLength));
        // serialize the unordered_map in m_fqi_all, item by item, key followed by val
        // first write the number of items in the map
        size_t numTotalTokens = m_fqi_all.size();
        ofs.write((char*)&numTotalTokens, sizeof(numTotalTokens));
        // and then the map itself
        for (auto& item : m_fqi_all)
        {
            size_t keyLen = item.first.size();
            ofs.write((char*)&keyLen, sizeof(size_t));
            auto keyStr = item.first;
            ofs.write(keyStr.c_str(), keyLen + 1);          // key
            ofs.write((char*)&item.second, sizeof(size_t)); // val
        }
        // next, serialize docs
        // here also, first the number of docs, followed by the docs
        size_t numDocs = m_docs.size();
        ofs.write((char*)&numDocs, sizeof(size_t));
        for (auto& doc : m_docs)
        {
            // num tokens
            size_t numDocTokens = doc.getDocTokenCount();
            ofs.write((char*)&numDocTokens, sizeof(numDocTokens));
            // search text (m_content)
            size_t searchTextLength = doc.m_searchText.size();
            ofs.write((char*)&searchTextLength, sizeof(searchTextLength));
            ofs.write(doc.m_searchText.c_str(), searchTextLength + 1);
            // content (stored and returned in results)
            size_t contentLength = doc.m_content.size();
            ofs.write((char*)&contentLength, sizeof(contentLength));
            ofs.write(doc.m_content.c_str(), contentLength + 1);
            // metadata
            size_t metadataLength = doc.m_metadata.size();
            ofs.write((char*)&metadataLength, sizeof(metadataLength));
            ofs.write(doc.m_metadata.c_str(), metadataLength + 1);
            // an id string
            size_t idLength = doc.m_id.size();
            ofs.write((char*)&idLength, sizeof(idLength));
            ofs.write(doc.m_id.c_str(), idLength + 1);
            // a numeric id
            ofs.write((char*)&doc.m_docId, sizeof(doc.m_docId));
            size_t numItemsInTokenDict = doc.m_tokenCountMap.size();
            ofs.write((char*)&numItemsInTokenDict, sizeof(numItemsInTokenDict));
            for (auto& item : doc.m_tokenCountMap)
            {
                size_t keyLen = item.first.size();
                ofs.write((char*)&keyLen, sizeof(size_t));
                auto keyStr = item.first;
                ofs.write(keyStr.c_str(), keyLen + 1);          // key
                ofs.write((char*)&item.second, sizeof(size_t)); // val
            }
        }
        ofs.close();

        return true;
    }
} // namespace gcutils